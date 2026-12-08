import { existsSync } from 'node:fs'
import { createRequire } from 'node:module'
import { dirname, isAbsolute, relative, resolve, sep } from 'node:path'
import { pathToFileURL } from 'node:url'
import { virtualNamespace, type CompilerPlugin } from './types'
import type { ImageData, ImageMeta } from '../../one-v3/src/imageDataContract'

const prefix = 'one-imagedata:'
const suffix = '?imagedata'

export type { ImageData, ImageMeta } from '../../one-v3/src/imageDataContract'

const emptyMeta: ImageMeta = { width: 0, height: 0, blurDataURL: '' }
type Sharp = (typeof import('sharp'))['default']

async function loadSharp(root: string): Promise<Sharp | undefined> {
  try {
    const require = createRequire(resolve(root, 'package.json'))
    const library: typeof import('sharp') = await import(
      pathToFileURL(require.resolve('sharp')).href
    )
    return library.default
  } catch {
    console.warn('[one] Install sharp in the app to generate image metadata')
    return undefined
  }
}

async function readImageMeta(file: string, read: Sharp | undefined): Promise<ImageMeta> {
  if (!read) return emptyMeta
  try {
    const image = read(file)
    const { width = 0, height = 0 } = await image.metadata()
    const blur = await image.resize(10).blur(1).jpeg({ quality: 40 }).toBuffer()
    return {
      width,
      height,
      blurDataURL: 'data:image/jpeg;base64,' + blur.toString('base64'),
    }
  } catch (error) {
    console.warn(`[one] Failed to process image metadata for ${file}`, error)
    return emptyMeta
  }
}

export async function getImageData(filePath: string): Promise<ImageData> {
  const root = process.cwd()
  const isPublic = filePath.startsWith('/')
  const file = isPublic
    ? resolve(root, 'public', filePath.slice(1))
    : resolve(root, filePath)
  const src = isPublic
    ? filePath
    : '/' + filePath.replace(/^\.\.?\//, '').replace(/^public\//, '')
  if (!existsSync(file)) {
    console.warn(`[one] getImageData: File not found: ${file}`)
    return { src, ...emptyMeta }
  }
  return { src, ...(await readImageMeta(file, await loadSharp(root))) }
}

export function imageData(
  root: string,
  publicDir: string,
  basePath = '',
): CompilerPlugin {
  const projectRoot = resolve(root)
  const publicRoot = resolve(root, publicDir)
  let sharp: Promise<Sharp | undefined> | undefined
  return {
    name: 'one:imagedata',
    resolve(specifier, importer) {
      if (!specifier.endsWith(suffix)) return
      const path = specifier.slice(0, -suffix.length)
      const isPublic = path.startsWith('/')
      const parent = importer.startsWith(`${virtualNamespace}:${prefix}`)
        ? importer.slice(`${virtualNamespace}:${prefix}`.length)
        : importer
      if (!isPublic && parent && !isAbsolute(parent)) return
      const file = isPublic
        ? resolve(publicRoot, path.slice(1))
        : resolve(parent ? dirname(parent) : projectRoot, path)
      const allowed = isPublic ? publicRoot : projectRoot
      const offset = relative(allowed, file)
      if (offset === '..' || offset.startsWith(`..${sep}`) || isAbsolute(offset)) return
      if (!existsSync(file)) return
      return { kind: 'virtual', id: prefix + file }
    },
    load: {
      filter: /^one-imagedata:/,
      async run(id) {
        const file = id.slice(prefix.length)
        const insidePublic = relative(publicRoot, file)
        const fromPublic =
          insidePublic !== '..' &&
          !insidePublic.startsWith(`..${sep}`) &&
          !isAbsolute(insidePublic)
        const src = `${basePath}/${relative(fromPublic ? publicRoot : projectRoot, file)
          .split(sep)
          .join('/')}`
        const metadata = await readImageMeta(
          file,
          await (sharp ??= loadSharp(projectRoot)),
        )
        return {
          contents: `export default ${JSON.stringify({ ...metadata, src })}`,
          loader: 'js',
          watchFiles: [file],
        }
      },
    },
  }
}
