import {
  existsSync,
  mkdirSync,
  readFileSync,
  readdirSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { dirname, isAbsolute, join, relative, resolve } from 'node:path'
import { frameworkFile } from '@one/bundler/framework-files'
import {
  nativeSourceContract,
  writeSwiftPackageArtifacts,
} from '@one/bundler/native-source-contract'
import { loadOneOptions, loadProjectRoutes } from '@one/bundler/project-options'
import {
  frameworkGeneratedHeader as generatedHeader,
  swiftPackageDirOf,
} from '@one/bundler/swift-package-id'
import { leavesFolder, posixSeparators } from '@one/host-paths'
import { publicPath, type RouteManifest, type RouteModule } from '@one/route-manifest'
import { routeDeclarations } from '@one/route-manifest/declarations'
import type { ProjectRoutes } from '@one/route-manifest/project'
import { identifier, routeBindings } from './bindings'
import { nativeRootSource, nativeSlotSource } from './nativeRoot'
import type {
  FrameworkRoute,
  GenerateOptions,
  GeneratedFramework,
  RouteLanguage,
} from './types'

// `file` relative to `directory` in its `/` form, where it lies below it
function below(directory: string, file: string) {
  const path = posixSeparators(relative(directory, file))
  if (path && !leavesFolder(path)) return path
}

// a relative import of `file` from a module in `directory`
export function relativeSpecifier(directory: string, file: string) {
  const path = posixSeparators(relative(directory, file))
  return path.startsWith('../') || isAbsolute(path) ? path : `./${path}`
}

// generated routes sit beside authored ones, never inside a routes folder or around it
export function overlapsAuthoredRoutes(
  output: string,
  { kind, directory }: Pick<ProjectRoutes, 'kind' | 'directory'>,
) {
  return (
    output === directory ||
    (kind === 'directory' && below(directory, output) !== undefined) ||
    below(output, directory) !== undefined
  )
}

export function frameworkRoutes(sourceRoot: string, manifest: RouteManifest) {
  const routes: FrameworkRoute[] = []
  const names = new Set<string>()
  const sources = new Set<string>()
  function add(
    module: RouteModule,
    layout: boolean,
    parentLayout?: string,
    api?: boolean,
  ) {
    const contextKey = module.file
    if (sources.has(contextKey)) return
    sources.add(contextKey)
    const file = resolve(sourceRoot, contextKey)
    const language: RouteLanguage = file.endsWith('.swift')
      ? 'swift'
      : file.endsWith('.kt')
        ? 'kotlin'
        : 'typescript'
    const name = identifier(
      contextKey
        .replace(/^\.\//, '')
        .replace(/(?:\+(?:ssr|ssg|spa))?\.(?:[jt]sx?|swift|kt)$/, '')
        .replaceAll('_layout', 'Layout'),
    )
    if (names.has(name)) throw new Error(`route type name collision: ${name}`)
    names.add(name)
    const route: FrameworkRoute = {
      file,
      language,
      contextKey,
      layout,
      name,
      path: publicPath(module.segments) + (api ? '+api' : ''),
      params: module.segments.flatMap((segment) =>
        'name' in segment
          ? [{ name: segment.name, deep: segment.kind === 'catchAll' }]
          : [],
      ),
      parentLayout,
    }
    if (language !== 'typescript') {
      const contract = nativeSourceContract(file, readFileSync(file, 'utf8'))
      if (contract.views.length !== 1 || contract.defaultView)
        throw new Error(
          `${file}: a native route must export one view and have no @main entry`,
        )
      const [view] = contract.views
      route.nativeView = view.name
      route.nativeViewProps = view.props
    }
    routes.push(route)
  }
  const parentLayouts = new Map<RouteModule, RouteModule | undefined>()
  for (const page of manifest.pages) {
    page.layouts.forEach((layout, index) =>
      parentLayouts.set(layout, page.layouts[index - 1]),
    )
  }
  for (const layout of manifest.layouts)
    add(layout, true, parentLayouts.get(layout)?.file)
  for (const route of manifest.api) add(route, false, undefined, true)
  for (const route of manifest.pages) add(route, false, route.layouts.at(-1)?.file)
  return routes
}

export function swiftRootLayout(routes: FrameworkRoute[]) {
  return routes.find(
    (route) =>
      route.layout &&
      route.path === '/' &&
      !route.parentLayout &&
      route.language === 'swift',
  )
}

export function swiftRouteBindings(
  routes: FrameworkRoute[],
  nativeRoot: FrameworkRoute | undefined,
  linked: boolean,
) {
  const usesSwift = routes.some((route) => route.language === 'swift')
  const source = ['import Foundation', ...(usesSwift ? ['import SwiftUI'] : []), '']
  source.push(routeBindings(routes, 'swift', Boolean(nativeRoot), linked))
  if (nativeRoot) source.push(nativeRootSource(routes, nativeRoot, linked))
  else if (routes.some((route) => route.language === 'swift' && route.layout))
    source.push(nativeSlotSource(linked))
  return source.join('\n')
}

export function writeFrameworkGeneratedFile(destination: string, content: string) {
  const text = generatedHeader + content
  if (existsSync(destination)) {
    const previous = readFileSync(destination, 'utf8')
    if (!previous.startsWith(generatedHeader))
      throw new Error(`refusing to overwrite authored file ${destination}`)
    if (previous === text) return
  }
  mkdirSync(dirname(destination), { recursive: true })
  writeFileSync(destination, text)
}

export async function generateFramework(
  options: GenerateOptions,
): Promise<GeneratedFramework> {
  const root = resolve(options.root)
  const config = await loadOneOptions(root)
  const projectRoutes = await loadProjectRoutes(root, config, options.routesDirectory)
  const { directory: sourceRoot } = projectRoutes
  const output = resolve(root, options.outputDirectory ?? 'generated')
  if (overlapsAuthoredRoutes(output, projectRoutes)) {
    throw new Error('generated routes must live outside the authored routes directory')
  }
  const { manifest, paths } = projectRoutes.scan({
    platform: options.platform,
    native: true,
    ignored: config.router?.ignoredRouteFiles,
    defaultMode: config.web?.defaultRenderMode,
  })
  if (!manifest.pages.length && !manifest.api.length)
    throw new Error(
      'No routes found. Add an index.tsx or a routes/ folder, or run one create <directory>.',
    )
  const routes = frameworkRoutes(sourceRoot, manifest)
  const apis = new Set(manifest.api.map(({ file }) => file))
  const expected = new Set<string>()
  function emit(file: string, content: string) {
    const destination = join(output, file)
    expected.add(destination)
    writeFrameworkGeneratedFile(destination, content)
  }
  const swift = 'OneRoutes.swift'
  const kotlin = 'OneRoutes.kt'
  const nativeRoot = swiftRootLayout(routes)
  emit(swift, swiftRouteBindings(routes, nativeRoot, false))
  const kotlinPackage = options.kotlinPackage ?? 'one.routes'
  if (!/^[A-Za-z_]\w*(\.[A-Za-z_]\w*)*$/.test(kotlinPackage))
    throw new Error(`invalid Kotlin package: ${kotlinPackage}`)
  emit(kotlin, `package ${kotlinPackage}\n\n${routeBindings(routes, 'kotlin')}`)
  if (nativeRoot) {
    emit(
      'OneNativeApp.swift',
      readFileSync(frameworkFile('packages/one-v3/native/OneNativeApp.swift'), 'utf8'),
    )
    const requests = routes.filter(
      (route) =>
        route.language === 'typescript' && !route.layout && !route.path.includes('+'),
    )
    if (requests.length) {
      emit(
        'native-routes.ts',
        `export const modules = {\n${requests.map((route) => `  ${JSON.stringify(route.contextKey)}: () => import(${JSON.stringify(relativeSpecifier(output, route.file))}),`).join('\n')}\n}\n`,
      )
      emit(
        'native-runtime.d.ts',
        "declare module 'virtual:one/server-loader' {\n  export function loaderURL(href: string): string\n}\n",
      )
    }
    emit(
      'native-entry.tsx',
      `import { AppRegistry } from 'react-native'\nimport NativeApp from './OneNativeApp.swift'\n${requests.length ? `import { OneRouteBridge } from './OneRoutes.swift'\nimport { NativeRouteHost } from 'one/native'\nimport { modules } from './native-routes'\nimport { loaderURL } from 'virtual:one/server-loader'\nfunction NativeRoot() { return <NativeRouteHost app={NativeApp} bridge={OneRouteBridge} modules={modules} loaderURL={loaderURL} /> }\n` : ''}AppRegistry.registerComponent('OneNative', () => ${requests.length ? 'NativeRoot' : 'NativeApp'})\n`,
    )
  }
  for (const route of routes) {
    if (nativeRoot) continue
    const key = route.contextKey.replace(/\.swift$/, '.tsx')
    const destination = join(output, 'routes', key)
    const specifier = (file: string) => relativeSpecifier(dirname(destination), file)
    let module: string
    if (route.language === 'typescript') {
      module = `${apis.has(route.contextKey) ? '' : `export { default } from ${JSON.stringify(specifier(route.file))}\n`}export * from ${JSON.stringify(specifier(route.file))}\n`
    } else {
      if (route.language === 'kotlin')
        throw new Error(
          `${route.file}: Kotlin route mounting needs the Android route host`,
        )
      const view = 'OneRouteView' + route.name
      const props = 'params={params} onNavigate={navigateNativeRoute} style={{ flex: 1 }}'
      const nativeModule = JSON.stringify(specifier(join(output, swift)))
      module = `import { lazy } from 'react'\nimport { navigateNativeRoute, useParams${route.layout ? ', NativeLayout' : ''} } from 'one/swift-layout'\nimport type { ${route.name}Params } from ${nativeModule}\nconst ${view} = lazy(() => import(${nativeModule}).then((module) => ({ default: module.${view} })))\n`
      module += `export default function ${route.name}Route() {\n  const params = useParams<${route.name}Params>()\n  return ${route.layout ? `<NativeLayout render={(slotName) => <${view} ${props} slotName={slotName} />} />` : `<${view} ${props} />`}\n}\n`
    }
    emit(join('routes', key), module)
  }
  emit('routes.d.ts', routeDeclarations(manifest))
  emit(
    'manifest.ts',
    'export default ' +
      JSON.stringify(
        {
          routes: routes.map(({ nativeViewProps: _, ...route }) => ({
            ...route,
            file: posixSeparators(relative(root, route.file)),
          })),
        },
        null,
        2,
      ) +
      '\n',
  )
  function removeStale(directory: string) {
    if (!existsSync(directory)) return
    for (const entry of readdirSync(directory, { withFileTypes: true })) {
      const file = join(directory, entry.name)
      if (entry.isDirectory()) removeStale(file)
      else if (
        !expected.has(file) &&
        readFileSync(file, 'utf8').startsWith(generatedHeader)
      )
        rmSync(file)
    }
  }
  removeStale(output)
  const swiftRoute = routes.find((route) => route.language === 'swift')
  if (swiftRoute) writeSwiftPackageArtifacts(swiftPackageDirOf(swiftRoute.file) ?? root)
  return {
    routes,
    routerRoot: posixSeparators(relative(root, join(output, 'routes'))),
    sourceRouterRoot: projectRoutes.routerRoot,
    swift: join(output, swift),
    kotlin: join(output, kotlin),
    nativeEntry: nativeRoot ? join(output, 'native-entry.tsx') : undefined,
    nativeApp: nativeRoot ? join(output, 'OneNativeApp.swift') : undefined,
    manifest,
    serverFiles: Object.fromEntries(
      paths
        .filter((file) => /\.[jt]sx?$/.test(file))
        .map((file) => [file, resolve(sourceRoot, file)]),
    ),
  }
}
