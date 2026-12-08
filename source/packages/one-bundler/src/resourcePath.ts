import { existsSync, statSync } from 'node:fs'
import { createRequire } from 'node:module'
import { dirname, isAbsolute, relative, resolve, sep } from 'node:path'
import { createPathsMatcher, getTsconfig } from './tsconfigPaths'

export function createResourcePathResolver(root: string, publicDir = 'public') {
  root = resolve(root)
  const publicRoot = resolve(root, publicDir)
  const config = getTsconfig(root)
  const matchPath = config && createPathsMatcher(config)
  return (name: string, importer: string) => {
    if (name.startsWith('/')) {
      const publicFile = resolve(publicRoot, `.${name}`)
      const offset = relative(publicRoot, publicFile)
      if (
        offset !== '..' &&
        !offset.startsWith(`..${sep}`) &&
        !isAbsolute(offset) &&
        existsSync(publicFile)
      )
        return { file: publicFile, publicPath: name }
      return { file: resolve(root, `.${name}`) }
    }
    if (name.startsWith('.') && isAbsolute(importer))
      return { file: resolve(dirname(importer), name) }
    const file = matchPath && matchPath(name).find(existsSync)
    if (file) return { file }
    if (!isAbsolute(importer)) return
    try {
      const file = createRequire(importer).resolve(name)
      if (isAbsolute(file)) return { file }
    } catch (error) {
      if (
        !(error instanceof Error) ||
        !('code' in error) ||
        (error.code !== 'MODULE_NOT_FOUND' &&
          error.code !== 'ERR_PACKAGE_PATH_NOT_EXPORTED')
      )
        throw error
    }
  }
}

export function resolveStylesheetResource(
  url: string,
  importer: string,
  resolveResource: ReturnType<typeof createResourcePathResolver>,
) {
  if (/^(?:#|[a-z][a-z\d+.-]*:|\/\/)/i.test(url)) return
  const offset = url.search(/[?#]/)
  const pathname = offset < 0 ? url : url.slice(0, offset)
  const suffix = offset < 0 ? '' : url.slice(offset)
  const local = /^[./]/.test(pathname) ? pathname : './' + pathname
  const resource = resolveResource(local, importer)
  if (resource && statSync(resource.file, { throwIfNoEntry: false })?.isFile())
    return { ...resource, suffix }
}
