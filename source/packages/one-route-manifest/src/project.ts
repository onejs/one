import { readdirSync, statSync } from 'node:fs'
import {
  basename,
  dirname,
  isAbsolute,
  join as hostJoin,
  relative as hostRelative,
  resolve as hostResolve,
} from 'node:path'

const posixPath = (value: string) => value.replaceAll('\\', '/')
const join = (...parts: string[]) => posixPath(hostJoin(...parts))
const relative = (from: string, to: string) => posixPath(hostRelative(from, to))
const resolve = (...parts: string[]) => posixPath(hostResolve(...parts))
const leavesFolder = (path: string) =>
  path === '..' || path.startsWith('../') || /^(?:[A-Za-z]:)?\//.test(path)
import { routeFiles } from './files'
import {
  compileRouteManifest,
  publicPath,
  parseRoutePattern,
  type RenderMode,
} from './manifest'
import {
  fileRenderMode,
  fileRouteEntries,
  fileStem,
  selectRouteFiles,
  type ManifestOptions,
  type RouteEntry,
} from './routeEntries'
import type { RouteConfig } from './config'

const flatRoute =
  /^(?:index|_layout|_middleware|_commands|_desktop|\+html|\+not-found|\+sitemap)(?:\+(?:ssg|ssr|spa|api))?$|(?:\.page(?:\+(?:ssg|ssr|spa|api))?|\+(?:ssg|ssr|spa|api))$/

type RouteSource =
  | { kind: 'config'; directory: string; file: string }
  | { kind: 'directory' | 'flat'; directory: string }

export function discoverRouteSource(
  root: string,
  explicitDirectory?: string,
): RouteSource {
  root = resolve(root)
  if (explicitDirectory !== undefined)
    return { kind: 'directory', directory: resolve(root, explicitDirectory) }
  for (const path of ['routes.ts', 'src/routes.ts']) {
    const file = resolve(root, path)
    if (statSync(file, { throwIfNoEntry: false })?.isFile())
      return { kind: 'config', directory: root, file }
  }
  for (const path of ['routes', 'src/routes', 'app']) {
    const directory = resolve(root, path)
    if (statSync(directory, { throwIfNoEntry: false })?.isDirectory())
      return { kind: 'directory', directory }
  }
  return { kind: 'flat', directory: root }
}

export type ProjectRoutes = Awaited<ReturnType<typeof discoverProjectRoutes>>

// `helpers` is the file behind `one/routes`, which a compiled `one` finds among its embedded files
export async function discoverProjectRoutes(
  root: string,
  helpers: string,
  explicitDirectory?: string,
) {
  root = resolve(root)
  const source = discoverRouteSource(root, explicitDirectory)
  let config =
    source.kind === 'config' ? await loadRouteConfig(source.file, helpers) : undefined
  const routerRoot = relative(root, source.directory) || '.'
  return {
    ...source,
    routerRoot,
    async reload(changed: string | undefined) {
      if (source.kind !== 'config' || (changed && changed !== source.file)) return false
      config = await loadRouteConfig(source.file, helpers)
      return true
    },
    watches(file: string) {
      if (source.kind === 'directory') return true
      const path = relative(source.directory, file)
      return !path
        .split('/')
        .some((part) => ['.git', '.one', 'dist', 'node_modules'].includes(part))
    },
    scan(options: ManifestOptions & { ignored?: readonly string[] } = {}) {
      const { kind, directory } = source
      const files =
        kind === 'config'
          ? []
          : routeFiles(directory, {
              ...options,
              ...(kind === 'flat' && {
                recursive: false,
                include: (path) => flatRoute.test(fileStem(path) ?? ''),
              }),
            })
      const entries =
        source.kind === 'config' && config
          ? configRouteEntries(config, source, options)
          : fileRouteEntries(files, options, { flat: kind === 'flat' })
      const manifest = compileRouteManifest(entries, options.defaultMode)
      const paths = [...new Set(entries.map(({ file }) => file))]
      const controls = selectRouteFiles(
        readdirSync(directory).filter((name) => /^_(commands|desktop)\./.test(name)),
        options,
      )
      return {
        manifest,
        paths,
        rootMiddleware: entries
          .filter(({ kind, scope }) => kind === 'middleware' && scope === '')
          .map(({ file }) => file),
        commands: controls.get('_commands')?.file,
        desktop: controls.get('_desktop')?.file,
      }
    },
  }
}

async function loadRouteConfig(file: string, helpers: string): Promise<RouteConfig> {
  const result = await Bun.build({
    entrypoints: [file],
    target: 'bun',
    packages: 'external',
    plugins: [
      {
        name: 'one:route-config',
        setup(build) {
          build.onResolve({ filter: /^one(?:\/routes)?$/ }, () => ({ path: helpers }))
          // a Windows path, the entry's included, starts with its drive, not `/`
          build.onResolve({ filter: /^(?![./]|node:|bun:)/ }, ({ path, importer }) =>
            isAbsolute(path)
              ? undefined
              : { path: Bun.resolveSync(path, dirname(importer)), external: true },
          )
        },
      },
    ],
  })
  const code = await result.outputs[0].text()
  const { default: routes }: { default?: unknown } = await import(
    'data:text/javascript;base64,' + Buffer.from(code).toString('base64')
  )
  if (!isRouteConfig(routes))
    throw new Error(`${file} must default export a One route config array`)
  return routes
}

function isRouteConfig(value: unknown): value is RouteConfig {
  return (
    Array.isArray(value) &&
    value.every((entry: unknown) => {
      if (!entry || typeof entry !== 'object' || !('kind' in entry)) return false
      if (entry.kind === 'dir')
        return (
          'prefix' in entry &&
          typeof entry.prefix === 'string' &&
          'directory' in entry &&
          typeof entry.directory === 'string'
        )
      if (entry.kind === 'group')
        return (
          'name' in entry &&
          typeof entry.name === 'string' &&
          'children' in entry &&
          isRouteConfig(entry.children)
        )
      if (!('file' in entry) || typeof entry.file !== 'string') return false
      if (entry.kind === 'api' || entry.kind === 'route') {
        if (!('path' in entry) || typeof entry.path !== 'string') return false
      }
      if (entry.kind === 'layout' || entry.kind === 'route' || entry.kind === 'index') {
        const options = 'options' in entry ? entry.options : undefined
        if (
          options !== undefined &&
          (!options ||
            typeof options !== 'object' ||
            ('mode' in options &&
              options.mode !== undefined &&
              options.mode !== 'ssg' &&
              options.mode !== 'ssr' &&
              options.mode !== 'spa'))
        )
          return false
        return (
          !('children' in entry) ||
          entry.children === undefined ||
          isRouteConfig(entry.children)
        )
      }
      return (
        entry.kind === 'api' ||
        entry.kind === 'middleware' ||
        entry.kind === 'document' ||
        entry.kind === 'notFound'
      )
    })
  )
}

function configParts(path: string) {
  return path
    .split('/')
    .filter(Boolean)
    .map((segment) => {
      const param = /^(:|\*)([\w-]+)(\?)?$/.exec(segment)
      if (param) {
        const name = (param[1] === '*' ? '...' : '') + param[2]
        return param[3] ? `[[${name}]]` : `[${name}]`
      }
      return segment === '*' ? '[...splat]' : segment
    })
}

function configRouteEntries(
  config: RouteConfig,
  source: Extract<RouteSource, { kind: 'config' }>,
  options: ManifestOptions & { ignored?: readonly string[] },
) {
  const entries: RouteEntry[] = []
  const base = dirname(source.file)
  const relativeFile = (file: string) => {
    const path = relative(source.directory, file)
    if (leavesFolder(path))
      throw new Error(`${source.file}: route source must be inside the project: ${file}`)
    return './' + path
  }
  const directories = new Map<string, string[]>()

  function resolveFile(reference: string) {
    const file = resolve(base, reference)
    const directory = dirname(file)
    const name = basename(file)
    const stem = fileStem(name)
    if (!stem) throw new Error(`${source.file}: unsupported route file ${reference}`)
    let siblings = directories.get(directory)
    if (!siblings) {
      siblings = readdirSync(directory, { withFileTypes: true })
        .filter((entry) => entry.isFile() || entry.isSymbolicLink())
        .map(({ name }) => name)
      directories.set(directory, siblings)
    }
    const explicitVariant =
      /\.(?:web|ios|android|macos|linux|windows|desktop|native)\.[^.]+$/.test(name)
    const candidates = siblings.filter((file) =>
      explicitVariant ? file === name : fileStem(file) === stem,
    )
    if (!candidates.length)
      throw new Error(`${source.file}: route file ${reference} does not exist`)
    const selected = selectRouteFiles(candidates, options).get(stem)
    if (selected) return relativeFile(join(directory, selected.file))
  }

  function visit(
    nodes: RouteConfig,
    prefix: string[],
    parents: readonly string[],
    inheritedMode?: RenderMode,
  ) {
    const scope = parents.at(-1) ?? ''
    nodes.forEach((node, index) => {
      const nested = `${scope}/${index}`
      const nestedParents = [...parents, nested]
      if (node.kind === 'group') {
        if (!/^[^/(),]+$/.test(node.name))
          throw new Error(`${source.file}: invalid route group ${node.name}`)
        visit(node.children, [...prefix, `(${node.name})`], nestedParents, inheritedMode)
        return
      }
      if (node.kind === 'dir') {
        const directory = resolve(base, node.directory)
        const files = routeFiles(directory, options)
        entries.push(
          ...fileRouteEntries(files, options, {
            prefix: [...prefix, ...configParts(node.prefix)],
            scope: nested,
            parents,
          }).map((entry) => ({
            ...entry,
            file: relativeFile(resolve(directory, entry.file)),
            mode: entry.mode ?? (entry.kind === 'page' ? inheritedMode : undefined),
          })),
        )
        return
      }
      const file = resolveFile(node.file)
      const parts =
        node.kind === 'route' || node.kind === 'api'
          ? [...prefix, ...configParts(node.path)]
          : node.kind === 'notFound'
            ? [...prefix, '+not-found']
            : prefix
      const suffix = fileRenderMode(fileStem(file ?? node.file) ?? '')
      const ownMode = 'options' in node ? node.options?.mode : undefined
      const mode = ownMode ?? (suffix === 'api' ? undefined : suffix)
      const add = (
        kind: RouteEntry['kind'],
        definitionScope = scope,
        routeMode = mode,
      ) => {
        if (file)
          entries.push({
            kind,
            parts,
            file,
            scope: definitionScope,
            parents,
            mode: routeMode,
          })
      }
      if (node.kind === 'layout' || (node.kind === 'route' && node.children?.length)) {
        add('layout', nested)
        const start = entries.length
        visit(node.children ?? [], parts, nestedParents, mode ?? inheritedMode)
        if (node.kind === 'layout') return
        const url = publicPath(parseRoutePattern(parts.join('/')))
        if (
          entries
            .slice(start)
            .some(
              (entry) =>
                entry.kind === 'page' &&
                publicPath(parseRoutePattern(entry.parts.join('/'))) === url,
            )
        )
          return
      }
      if (node.kind === 'index' || node.kind === 'notFound' || node.kind === 'route')
        add('page', scope, mode ?? inheritedMode)
      else add(node.kind)
    })
  }
  visit(config, [], [''])
  return entries
}
