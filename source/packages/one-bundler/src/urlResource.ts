import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { existsSync, readFileSync, statSync } from 'node:fs'
import { mkdir, writeFile } from 'node:fs/promises'
import { leavesFolder } from '@one/host-paths'
import { basename, dirname, extname, relative, resolve } from '@one/host-paths/path'
import { oneBrowserKernelPaths } from './browserKernels'
import { bunExecutable, bunEnvironment } from './bunProcess'
import { frameworkFile } from './frameworkFiles'
import { hashedAssetDirectory } from './hashedAssets'
import { parseSync, Visitor } from './oxc'
import { createResourcePathResolver, resolveStylesheetResource } from './resourcePath'
import { SourceEdits } from './sourceEdits'
import { composeSourceMaps } from './sourceMap'
import type { BuildEnvironment, CompilerPlugin } from './types'

const prefix = 'one-url:'
const browserKernels = new Map(
  oneBrowserKernelPaths.map(({ asset, name }) => [
    frameworkFile('packages/one-v3/' + asset),
    name,
  ]),
)
export const urlAssetExtensions = [
  ...[
    'apng',
    'bmp',
    'png',
    'jpg',
    'jpeg',
    'jfif',
    'pjpeg',
    'pjp',
    'gif',
    'svg',
    'ico',
    'webp',
  ],
  ...[
    'avif',
    'cur',
    'jxl',
    'mp4',
    'webm',
    'ogg',
    'mp3',
    'wav',
    'flac',
    'aac',
    'opus',
    'mov',
  ],
  ...[
    'm4a',
    'vtt',
    'woff',
    'woff2',
    'eot',
    'ttf',
    'otf',
    'webmanifest',
    'pdf',
    'txt',
    'glb',
    'gltf',
    'usdz',
    'hdr',
    'exr',
    'ktx2',
  ],
].map((extension) => `.${extension}`)
const urlAsset = new RegExp(
  `^one-url:|(?:${urlAssetExtensions.map((extension) => `\\${extension}`).join('|')})$`,
  'i',
)
const importMetaUrlAssetExtensions = new Set([...urlAssetExtensions, '.wasm'])

function svgDataUrl(content: Buffer) {
  const text = content.toString()
  if (
    text.includes('<text') ||
    text.includes('<foreignObject') ||
    /"[^"']*'[^"]*"|'[^'"]*"[^']*'/.test(text)
  )
    return `data:image/svg+xml;base64,${content.toString('base64')}`
  return `data:image/svg+xml,${text.trim().replaceAll(/>\s+</g, '><').replaceAll('"', "'").replaceAll('%', '%25').replaceAll('#', '%23').replaceAll('<', '%3c').replaceAll('>', '%3e').replaceAll(/\s+/g, '%20')}`
}

export function createUrlResource(root: string, publicDir = 'public', basePath = '') {
  const resolvePath = createResourcePathResolver(root, publicDir)
  const assets = new Map<string, Blob>()
  const builtKernels = new Map<string, string>()
  function emitAssetUrl(file: string, content: Buffer, environment: BuildEnvironment) {
    const hash = createHash('sha256').update(content).digest('hex').slice(0, 16)
    const directory =
      environment.mode === 'development' ? '/__one/url/' : `/${hashedAssetDirectory}/`
    const url = `${directory}${hash}-${encodeURIComponent(basename(file))}`
    assets.set(url, new Blob([new Uint8Array(content)], { type: Bun.file(file).type }))
    return (url.startsWith('/') ? basePath : '') + url
  }
  const plugin: CompilerPlugin = {
    name: 'one:url-resource',
    resolve(specifier, importer, environment) {
      if (importer.endsWith('.css')) {
        const resource = resolveStylesheetResource(specifier, importer, resolvePath)
        if (resource && urlAsset.test(resource.file))
          return {
            kind: 'file',
            path:
              emitAssetUrl(resource.file, readFileSync(resource.file), environment) +
              resource.suffix,
            external: true,
          }
        if (resource?.publicPath)
          return { kind: 'file', path: basePath + specifier, external: true }
      }
      const question = specifier.indexOf('?')
      if (question < 0) return
      const hashAt = specifier.indexOf('#', question)
      const params = new URLSearchParams(
        specifier.slice(question + 1, hashAt < 0 ? undefined : hashAt),
      )
      if (!params.has('url')) return
      const name = specifier.slice(0, question)
      const hash = hashAt < 0 ? '' : specifier.slice(hashAt)
      const path = resolvePath(name, importer)
      if (!path) return
      const mode = path.publicPath
        ? 'public'
        : params.has('no-inline')
          ? 'no-inline'
          : params.has('inline')
            ? 'inline'
            : 'auto'
      const suffix = path.publicPath ? `${path.publicPath}${hash}` : hash
      return {
        kind: 'virtual',
        id: `${prefix}${mode}:${Buffer.from(path.file).toString('base64url')}:${Buffer.from(suffix).toString('base64url')}`,
      }
    },
    load: {
      filter: urlAsset,
      run(id, environment, kind) {
        let mode = 'no-inline'
        let file = id
        let suffix = ''
        if (kind === 'virtual') {
          if (!id.startsWith(prefix)) return
          const [resourceMode, encoded, suffixEncoded = ''] = id
            .slice(prefix.length)
            .split(':')
          if (!encoded) throw new Error(`invalid resource id: ${id}`)
          mode = resourceMode
          file = Buffer.from(encoded, 'base64url').toString()
          suffix = Buffer.from(suffixEncoded, 'base64url').toString()
        }
        if (mode === 'public')
          return {
            loader: 'js',
            contents: `module.exports = ${JSON.stringify(basePath + suffix)}`,
            watchFiles: [file],
          }
        const kernel = browserKernels.get(file)
        if (kernel && !existsSync(file)) {
          let binary = builtKernels.get(kernel)
          if (!binary) {
            binary = execFileSync(
              bunExecutable,
              [
                '--no-env-file',
                frameworkFile('packages/peach-engine/core-abi/closure/build-gestures.ts'),
                kernel,
              ],
              {
                encoding: 'utf8',
                env: bunEnvironment(),
                stdio: ['ignore', 'pipe', 'inherit'],
                windowsHide: true,
              },
            ).trim()
            builtKernels.set(kernel, binary)
          }
          file = binary
        }
        const content = readFileSync(file)
        const mime = Bun.file(file).type
        const isLfs = content
          .subarray(0, 42)
          .toString()
          .startsWith('version https://git-lfs.github.com/spec/v1')
        const inline =
          mode === 'inline' ||
          (mode !== 'no-inline' &&
            !kernel &&
            environment.mode === 'production' &&
            content.length < 4096 &&
            !isLfs &&
            !file.endsWith('.html') &&
            !(file.endsWith('.svg') && suffix))
        let url: string
        if (inline)
          url = file.endsWith('.svg')
            ? svgDataUrl(content)
            : `data:${mime};base64,${content.toString('base64')}`
        else url = emitAssetUrl(file, content, environment)
        return {
          loader: 'js',
          contents: `${kernel ? 'export default' : 'module.exports ='} ${JSON.stringify(url + suffix)}`,
          watchFiles: [file],
        }
      },
    },
    transform: {
      filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
      run(module, id, environment, kind) {
        const source = module.contents
        if (
          kind !== 'file' ||
          environment.consumer !== 'client' ||
          typeof source !== 'string' ||
          !source.includes('import.meta.url')
        )
          return
        const syntax = parseSync(
          id,
          source,
          /\.[cm]?js$/.test(id) ? { lang: 'jsx' } : undefined,
        )
        const edits = new SourceEdits(source)
        const files = new Set(module.watchFiles)
        let changed = false
        new Visitor({
          NewExpression(node) {
            if (
              node.callee.type !== 'Identifier' ||
              node.callee.name !== 'URL' ||
              node.arguments.length !== 2
            )
              return
            const [path, base] = node.arguments
            if (
              path.type !== 'Literal' ||
              typeof path.value !== 'string' ||
              !/^\.\.?\//.test(path.value) ||
              base.type !== 'MemberExpression' ||
              base.computed ||
              base.property.type !== 'Identifier' ||
              base.property.name !== 'url' ||
              base.object.type !== 'MetaProperty' ||
              base.object.meta.name !== 'import'
            )
              return
            const suffixAt = path.value.search(/[?#]/)
            const rawPath = suffixAt < 0 ? path.value : path.value.slice(0, suffixAt)
            const suffix = suffixAt < 0 ? '' : path.value.slice(suffixAt)
            if (!importMetaUrlAssetExtensions.has(extname(rawPath).toLowerCase())) return
            const file = resolve(dirname(id), rawPath)
            if (!statSync(file, { throwIfNoEntry: false })?.isFile()) return
            files.add(file)
            changed = true
            const url = emitAssetUrl(file, readFileSync(file), environment)
            edits.overwrite(path.start, path.end, JSON.stringify(url + suffix))
            // development modules see a file: import.meta.url; the page's dev
            // server serves the asset
            if (environment.mode === 'development')
              edits.overwrite(base.start, base.end, 'globalThis.location.href')
          },
        }).visit(syntax.program)
        if (!changed) return
        const map = edits
          .generateMap({ source: id, includeContent: true, hires: 'boundary' })
          .toString()
        return {
          ...module,
          contents: edits.toString(),
          map: composeSourceMaps(map, module.map),
          watchFiles: [...files],
        }
      },
    },
  }
  return { plugin, assets }
}

export async function emitUrlAssets(
  outdir: string,
  assets: ReadonlyMap<string, Blob>,
  reserved: ReadonlySet<string>,
) {
  outdir = resolve(outdir)
  const paths: string[] = []
  for (const [url, blob] of assets) {
    const path = resolve(outdir, `.${decodeURIComponent(url)}`)
    const offset = relative(outdir, path)
    if (leavesFolder(offset))
      throw new Error(`URL asset escapes output directory: ${url}`)
    if (reserved.has(path))
      throw new Error(`URL asset collides with generated output: ${path}`)
    await mkdir(dirname(path), { recursive: true })
    await writeFile(path, new Uint8Array(await blob.arrayBuffer()))
    paths.push(path)
  }
  return paths
}
