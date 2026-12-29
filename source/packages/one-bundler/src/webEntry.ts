import { projectRouteKey, type RouteModule } from '@one/route-manifest'
import { environmentAliases } from './environmentAliases'
import { frameworkModule } from './frameworkFiles'
import { isAbsolute, relative, resolve } from './hostPaths'
import { resolvePath } from './resolvePath'
import { createRouteDiscovery } from './routeDiscovery'
import { resolveStageRuntime, stageRuntimeDirectory } from './webStage'
import type { OneProjectOptions, WebAppFlags } from './projectOptions'
import type { CompilerPlugin } from './types'
import type { ProjectRoutes } from '@one/route-manifest/project'

export function resolveWebRenderer(
  root: string,
  renderer = frameworkModule('packages/one-v3/src/router/web'),
) {
  const specifier =
    isAbsolute(renderer) || renderer.startsWith('.') ? resolve(root, renderer) : renderer
  return resolvePath(specifier, root)
}

export const clientRoutesGlobal = 'globalThis.__ONE_BUN_ROUTES__'

function routeSource({ segments: _segments, ...route }: RouteModule) {
  return JSON.stringify(route)
}

export async function createWebEntry(options: {
  root: string
  projectRoutes: ProjectRoutes
  oneOptions: OneProjectOptions
  development: boolean
  cacheKey: string
  flags?: WebAppFlags
  renderer?: string
  headlessRuntime?: string
  registerWorker: (path: string, contents: string) => string
}) {
  const { routerRoot, directory: appDir } = options.projectRoutes
  const scan = createRouteDiscovery(options)
  const built = options.development ? undefined : scan()
  const discover = () => built ?? scan()
  const pageEntries =
    !options.headlessRuntime &&
    !options.renderer &&
    options.oneOptions.web?.renderer !== 'canvas'
      ? built?.renderPaths
      : undefined
  const devtools = options.oneOptions.devtools
  const devtoolsPlugins =
    options.development && typeof devtools === 'object' ? (devtools.plugins ?? []) : []
  const aliases = devtoolsPlugins.length
    ? environmentAliases(options.root, options.oneOptions.alias)
    : undefined
  const pluginPaths = devtoolsPlugins.flatMap<[string, string]>((specifier) => {
    const input = specifier.startsWith('.') ? resolve(options.root, specifier) : specifier
    try {
      const resolved = aliases?.resolve?.(
        input,
        resolve(options.root, 'index.html'),
        { name: 'client', consumer: 'client', mode: 'development', platform: 'web' },
        'import',
      )
      if (resolved?.kind === 'virtual') {
        console.warn(`[one] Devtools plugin "${specifier}" resolved to a virtual module`)
        return []
      }
      return [[specifier, resolved?.path ?? resolvePath(input, options.root)]]
    } catch {
      console.warn(`[one] Could not resolve devtools plugin "${specifier}"`)
      return []
    }
  })
  const id = options.development ? 'client' : 'c'
  const renderer = resolveWebRenderer(options.root, options.renderer)
  const bootstrap = options.renderer
    ? `import {createApp} from ${JSON.stringify(renderer)};`
    : `import {mountManifestApp as createApp} from ${JSON.stringify(frameworkModule('packages/one-v3/src/router/webMount'))};`
  const setup = options.oneOptions.setupFile
  const clientSetup = typeof setup === 'string' ? setup : setup?.client
  const setupModule = clientSetup && resolve(options.root, clientSetup)
  const routeManifest = frameworkModule('packages/one-route-manifest/src/manifest')
  const plugin: CompilerPlugin = {
    name: 'one:client-entry',
    resolve(specifier) {
      if (specifier === `virtual:${id}`) return { kind: 'virtual', id }
    },
    load: {
      filter: new RegExp(`^${id}$`),
      run() {
        const { renderPaths, info, commands } = discover()
        const { layouts, pages, document } = info.manifest
        const layoutIndices = new Map(layouts.map(({ file }, index) => [file, index]))
        const pageSource = pages.map(
          ({ layouts, middlewares: _middlewares, ...route }) => {
            const references = layouts
              .map(({ file }) => `layouts[${layoutIndices.get(file)}]`)
              .join(',')
            return `${routeSource(route).slice(0, -1)},layouts:[${references}],middlewares:[]}`
          },
        )
        const manifest = `import {parseRoutePattern} from ${JSON.stringify(routeManifest)};
const withSegments=(route)=>{route.segments=parseRoutePattern(route.pattern);return route;};
const layouts=[${layouts.map(routeSource).join(',')}].map(withSegments);
const manifest={pages:[${pageSource.join(',')}].map(withSegments),api:[],layouts,middleware:[],document:${JSON.stringify(document)}};`
        const routes = renderPaths
          .map(
            (path) =>
              `${JSON.stringify(options.headlessRuntime || options.renderer || options.oneOptions.web?.renderer === 'canvas' ? projectRouteKey(routerRoot, path) : path)}:()=>import(${JSON.stringify(resolve(appDir, path))})`,
          )
          .join(',')
        const setupPromise = setupModule
          ? `()=>import(${JSON.stringify(setupModule)})`
          : 'undefined'
        if (options.headlessRuntime) {
          const page = frameworkModule('packages/one-v3/src/testing/headlessPage')
          return {
            loader: 'js',
            contents: `import {headlessPage} from ${JSON.stringify(page)};
import {mountHeadless} from ${JSON.stringify(options.headlessRuntime)};
const routes={${routes}};
${manifest}
const routerRoot=${JSON.stringify(routerRoot)};
export const mount=(host,styles)=>headlessPage(mountHeadless,{routes,manifest,routerRoot},${setupPromise},host,styles);`,
          }
        }
        if (options.oneOptions.web?.renderer === 'canvas') {
          if (
            info.manifest.pages.some(
              ({ mode, layouts }) =>
                mode !== 'spa' ||
                layouts.some(({ mode }) => mode === 'ssr' || mode === 'ssg'),
            )
          )
            throw new Error('The canvas renderer requires SPA page routes.')
          const runtime = resolveStageRuntime(
            resolve(options.root, stageRuntimeDirectory),
            options.development,
          )
          const asset = (file: string) =>
            '/' + relative(options.root, file) + '?url&no-inline'
          const app = frameworkModule('packages/one-v3/src/stage/webWorkerApp')
          const page = frameworkModule('packages/one-v3/src/stage/webPage')
          const worker = options.registerWorker(
            resolve(options.root, 'one.stage'),
            `
import stage from ${JSON.stringify(runtime.worker)};
import wasm from ${JSON.stringify(asset(runtime.wasm))};
import font from ${JSON.stringify(asset(runtime.font))};
import {stageWebApp} from ${JSON.stringify(app)};
const routerRoot=${JSON.stringify(routerRoot)};
${manifest}
const routes={${routes}};
stage.runStage(()=>stageWebApp({routes,manifest,routerRoot}),{wasm,fonts:[{src:font}]});`,
          )
          return {
            loader: 'js',
            contents: `import {startStagePage} from ${JSON.stringify(page)}; startStagePage(${JSON.stringify(worker)});`,
          }
        }
        const warmStart =
          !options.renderer && options.flags?.warmStart !== undefined
            ? `import {getWarmState} from ${JSON.stringify(frameworkModule('packages/one-v3/src/router/warmState'))};getWarmState();`
            : ''
        const seedBackStack = !options.renderer && layouts.length > 0
        const commandFile = commands && resolve(appDir, commands)
        const pluginImports = pluginPaths
          .map(
            ([specifier, path]) =>
              `import(${JSON.stringify(path)}).then(module=>{(globalThis.__oneDevtoolsPlugins??=[]).push(module.default??module)}).catch(error=>console.error('[One DevTools] Failed to load plugin '+${JSON.stringify(specifier)},error));`,
          )
          .join('\n')
        // keep deployment identity in the document so the same code keeps the same URL.
        const cacheKey =
          options.development || options.renderer
            ? JSON.stringify(options.cacheKey)
            : 'globalThis.__one_server_context__?.cacheKey'
        const styles = options.development
          ? ''
          : `import {loadClientStyles} from ${JSON.stringify(frameworkModule('packages/one-bundler/src/clientStyles'))};
const routeStyles=${clientRoutesGlobal};
const initialCss=globalThis.__one_server_context__?.css?.flatMap(path=>routeStyles?.includes[path]??[path]);
const loadRouteStyles=(path,park)=>loadClientStyles(routeStyles?.files[path],initialCss,park);`
        return {
          loader: 'js',
          contents: `${bootstrap}
${warmStart}
${seedBackStack ? `import {seedInitialBackStack as seedBackStack} from ${JSON.stringify(frameworkModule('packages/one-v3/src/router/initialRoute'))};` : ''}
${styles}
${pluginImports}
const routerRoot=${JSON.stringify(routerRoot)};
const routes=${pageEntries ? 'routeStyles.modules' : '{' + routes + '}'};
${manifest}
createApp({routes,manifest,routerRoot,${seedBackStack ? 'seedBackStack,' : ''}flags:${JSON.stringify(options.flags)},linking:${JSON.stringify(options.oneOptions.router?.linking)},cacheKey:${cacheKey},development:${options.development},getSetupPromise:${setupPromise}${commandFile ? `,commands:()=>import(${JSON.stringify(commandFile)})` : ''}${options.development ? '' : ',loadRouteStyles'}});`,
        }
      },
    },
  }
  return {
    id,
    plugin,
    renderer,
    setupModule,
    pageEntries,
    manifest: () => discover().info.manifest,
    signature() {
      const { info, commands } = discover()
      return JSON.stringify([info.manifest, commands])
    },
  }
}
