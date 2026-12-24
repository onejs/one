import { createHash } from 'node:crypto'
import { existsSync, readFileSync } from 'node:fs'
import { mkdir, writeFile } from 'node:fs/promises'
import { dirname, extname, isAbsolute, join, resolve } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { frameworkFile } from '@one/bundler/framework-files'
import { nativePublicFiles } from '@one/bundler/project-options'
import { publicPath } from '@one/route-manifest'
import { loaderRequestPath } from '@one/route-manifest/loaders'
import { CORE_STUBS } from '@peach/globals/guest-modules/stub-tiers'
import { insertPackageVersionsFooter } from '@peach/globals/package-versions'
import { insertNativeAppIdentityFooter } from 'peachsim/native-app-identity'
import { generateAndroidApp, generateIOSApp } from '../../one-v3/src/build/iosApp'
import { packedEngineInputDirectory } from './appInput'
import {
  buildCoreAppRelease,
  bundleReleaseAot,
  createCoreAppDevEngine,
} from './bundleApp'
import {
  HOSTED_PEACH_CORE_ABI_ANDROID_KEYS,
  HOSTED_PEACH_CORE_ABI_SET,
} from './hostedCoreAbiKeys'
import { readIosNativeIdentity } from './peachAppIdentity'
import { lazySdkFacadeGlobals, pruneUnusedSdkFacadeGlobals } from './sdkFacadeGlobals'
import type { NativeEngineOptions } from './engine'
import type { CompilerPlugin } from '@one/bundler'

const HOST_PREFIX = 'one-peach-hosted:'
const ONE_TENANT_HOST_MODULE = 'peachsim/one-tenant'
const HOSTED_ENTRY_MODULE = '@one/native-engine/peach'
const PEACH_CORE_ABI_PREFIX = 'peach-core-abi'
const HOSTED_NATIVE_REVISION = 'hosted'
const CORE_ABI_MARKERS = [
  '/peach-engine/core-abi/',
  '/one-runtime/src/',
  `/${packedEngineInputDirectory}/core-abi/`,
  `/${packedEngineInputDirectory}/shared/`,
] as const

const fontLoader = frameworkFile('packages/one-v3/src/platform/fonts/loader')
const fontLoaderPeach = frameworkFile(
  'packages/one-v3/src/platform/fonts/loader.peach.ts',
)
const devClientPath = frameworkFile('packages/one-native-engine/src/client.ts')

// minimal Metro __d/__r runtime for hosted Peach bundles (matches textBundleFormat's metro check)
const METRO_HOSTED_RUNTIME = `"use strict";
(function(global){
var modules=new Map();
function clear(){modules=new Map();return modules;}
function define(factory,moduleId,dependencyMap){if(!modules.has(moduleId))modules.set(moduleId,{factory:factory,dependencyMap:dependencyMap,isInitialized:false,publicModule:{exports:{}}});}
function metroRequire(moduleId){var mod=modules.get(moduleId);if(!mod)throw new Error('Requiring unknown module "'+moduleId+'".');if(mod.isInitialized)return mod.publicModule.exports;mod.isInitialized=true;mod.publicModule.id=moduleId;mod.factory(global,metroRequire,metroImportDefault,metroImportAll,mod.publicModule,mod.publicModule.exports,mod.dependencyMap);return mod.publicModule.exports;}
function metroImportDefault(moduleId){var ex=metroRequire(moduleId);return ex&&ex.__esModule?ex.default:ex;}
function metroImportAll(moduleId){var ex=metroRequire(moduleId);if(ex&&ex.__esModule)return ex;var out={default:ex};if(ex)for(var k in ex)if(Object.prototype.hasOwnProperty.call(ex,k))out[k]=ex[k];return out;}
metroRequire.importDefault=metroImportDefault;
metroRequire.importAll=metroImportAll;
global.__r = metroRequire;
global.__d = define;
global.__c = clear;
})(globalThis);`

function safeFooterJson(value: unknown): string {
  return JSON.stringify(value)
    .replace(/\u2028/g, '\\u2028')
    .replace(/\u2029/g, '\\u2029')
    .replace(/<\//g, '<\\/')
}

const HOSTED_PEACH_CORE_ABI_ANDROID_SET: ReadonlySet<string> = new Set(
  HOSTED_PEACH_CORE_ABI_ANDROID_KEYS,
)

function hostedCoreAbiKey(
  specifier: string,
  importer: string,
  platform: 'ios' | 'android',
): string | undefined {
  const candidate = specifier.startsWith('peach-engine/')
    ? '/' + specifier
    : specifier.startsWith('@one/runtime/')
      ? '/one-runtime/src/' + specifier.slice('@one/runtime/'.length)
      : isAbsolute(specifier)
        ? posixSeparators(specifier)
        : specifier.startsWith('.')
          ? posixSeparators(resolve(dirname(importer), specifier))
          : undefined
  if (!candidate) return undefined
  for (const marker of CORE_ABI_MARKERS) {
    const at = candidate.indexOf(marker)
    if (at < 0) continue
    const subpath = candidate.slice(at + marker.length).replace(/\.[cm]?[jt]sx?$/, '')
    if (
      HOSTED_PEACH_CORE_ABI_SET.has(subpath) ||
      (platform === 'android' && HOSTED_PEACH_CORE_ABI_ANDROID_SET.has(subpath))
    ) {
      return `${PEACH_CORE_ABI_PREFIX}/${subpath}`
    }
  }
  return undefined
}

function readInstalledOneVersion(root: string): string | undefined {
  const file = join(root, 'node_modules/one/package.json')
  if (!existsSync(file)) return undefined
  try {
    const parsed: unknown = JSON.parse(readFileSync(file, 'utf8'))
    if (
      typeof parsed === 'object' &&
      parsed !== null &&
      'version' in parsed &&
      typeof parsed.version === 'string'
    )
      return parsed.version
  } catch {
    return undefined
  }
  return undefined
}

export type HostedPeachReleaseOptions = {
  root: string
  output: string
  bun: string
  platform?: 'ios' | 'android'
  dependencyRoot?: string
  origin?: string
}

export type HostedPeachDevOptions = HostedPeachReleaseOptions & {
  serverUrl?: string
  hotPath?: string
  deferredRouteUrl?: string
  onUpdate?: NativeEngineOptions['onUpdate']
}

// standalone One installs and built-in apps compile against Peach's hosted One
// tenant and commit-pinned prebuilt OneNativeControls instead of linking their
// own Swift, so a bundle carries only the app's code and assets.
async function prepareHostedCompile(
  options: HostedPeachReleaseOptions,
  development: boolean,
) {
  const root = resolve(options.root)
  const output = resolve(options.output)
  const platform = options.platform ?? 'ios'
  await mkdir(output, { recursive: true })
  const generateApp = () =>
    platform === 'android'
      ? generateAndroidApp(root, output, { defer: true, development })
      : generateIOSApp(root, output, { defer: true, development, wasm: true })
  const app = await generateApp()
  const files = new Map<string, Blob>()
  const origin = options.origin ?? ''
  // a release reads loaders and public files from the app's own server
  const server = development
    ? origin
    : process.env.ONE_SERVER_URL || app.options.app?.url || origin

  function moduleAsset(file: string) {
    const bytes = readFileSync(file)
    const path =
      '/__peach/one-core/' +
      createHash('sha256').update(bytes).digest('hex') +
      extname(file)
    files.set(path, new Blob([bytes], { type: Bun.file(file).type }))
    return origin + path
  }

  const identity =
    platform === 'ios'
      ? await readIosNativeIdentity(app.options.native, output, root, moduleAsset)
      : undefined
  const entry = join(output, 'one-peach-hosted-entry.ts')
  async function writeEntry(generated: Awaited<ReturnType<typeof generateApp>>) {
    const source = `import { registerHostedPeachTenant } from ${JSON.stringify(ONE_TENANT_HOST_MODULE)}
${development ? `import { installPeachDevHost } from ${JSON.stringify(devClientPath)}` : ''}
registerHostedPeachTenant({
  platform: ${JSON.stringify(platform)},
  ${development ? 'installDevHost: installPeachDevHost,' : ''}
  backgroundWorkers: __onePeachBackgroundWorkers,
  start: () => import(${JSON.stringify(generated.entry)}).then(({ start }) => start()),
})
`
    if (!existsSync(entry) || readFileSync(entry, 'utf8') !== source)
      await writeFile(entry, source)
  }
  await writeEntry(app)

  const hostModules = new Set<string>([
    ONE_TENANT_HOST_MODULE,
    'react',
    'react/jsx-runtime',
    'react-native',
  ])
  const host: CompilerPlugin = {
    name: 'one-peach-hosted',
    syntax: lazySdkFacadeGlobals,
    resolve(specifier, importer) {
      if (specifier === 'virtual:one/server-loader')
        return { kind: 'virtual', id: HOST_PREFIX + 'server-loader' }
      const coreModule = specifier.startsWith('peach-engine/')
        ? frameworkFile('packages/' + specifier)
        : isAbsolute(specifier)
          ? specifier
          : specifier.startsWith('.')
            ? resolve(dirname(importer), specifier)
            : undefined
      if (coreModule && coreModule.replace(/\.[cm]?[jt]sx?$/, '') === fontLoader)
        return { kind: 'file', path: fontLoaderPeach }
      if (
        (specifier === 'react-native' || specifier.startsWith('react-native/')) &&
        /\/OneNative\w+NativeComponent\.native\.[jt]sx?$/.test(posixSeparators(importer))
      ) {
        const key = `${PEACH_CORE_ABI_PREFIX}/ios/swift-ui-codegen`
        hostModules.add(key)
        return { kind: 'virtual', id: HOST_PREFIX + key }
      }
      if (
        specifier ===
        'react-native/Libraries/Components/AccessibilityInfo/AccessibilityInfo'
      ) {
        hostModules.add('react-native')
        return { kind: 'virtual', id: HOST_PREFIX + 'accessibility' }
      }
      if (specifier === 'react/jsx-dev-runtime') {
        hostModules.add('react/jsx-runtime')
        return { kind: 'virtual', id: HOST_PREFIX + 'jsx-dev-runtime' }
      }
      if (
        specifier === ONE_TENANT_HOST_MODULE ||
        specifier === 'react' ||
        specifier === 'react/jsx-runtime' ||
        specifier === 'react-native' ||
        specifier === 'peach-kit/ui' ||
        (specifier.startsWith('react-native/Libraries/') && CORE_STUBS.has(specifier))
      ) {
        hostModules.add(specifier)
        return { kind: 'virtual', id: HOST_PREFIX + specifier }
      }
      const abiKey = hostedCoreAbiKey(specifier, importer, platform)
      if (abiKey) {
        hostModules.add(abiKey)
        return { kind: 'virtual', id: HOST_PREFIX + abiKey }
      }
    },
    load: {
      filter: /^one-peach-hosted:/,
      run(id) {
        if (id === HOST_PREFIX + 'server-loader')
          return {
            loader: 'js',
            contents: `import { loaderRequestPath } from '@one/route-manifest/loaders'
export function loaderURL(href) {
  const url = new URL(href, ${JSON.stringify(server)} || globalThis.location.href)
  return new URL(loaderRequestPath({ pathname: url.pathname, search: url.search, cacheKey: '0', development: ${development}, native: true }), url).href
}`,
          }
        if (id === HOST_PREFIX + 'accessibility')
          return {
            loader: 'js',
            contents:
              'module.exports = globalThis.__onePeachHostModules["react-native"].AccessibilityInfo',
          }
        if (id === HOST_PREFIX + 'jsx-dev-runtime')
          return {
            loader: 'js',
            contents: `const runtime = globalThis.__onePeachHostModules["react/jsx-runtime"]
exports.Fragment = runtime.Fragment
exports.jsxDEV = (type, props, key, isStaticChildren) =>
  (isStaticChildren ? runtime.jsxs : runtime.jsx)(type, props, key)`,
          }
        const key = id.slice(HOST_PREFIX.length)
        const registry = key.startsWith('react-native/Libraries/')
          ? '__sootsim_config_package_modules'
          : '__onePeachHostModules'
        return {
          loader: 'js',
          contents: `const mod = globalThis.${registry}?.[${JSON.stringify(key)}];
if (!mod) throw new Error('Missing Peach host module: ' + ${JSON.stringify(key)});
module.exports = mod;`,
        }
      },
    },
  }

  const oneVersion = readInstalledOneVersion(root)
  const versions: Record<string, string> = {
    'react-native': '0.88.0',
    'react-native-safe-area-context': '5.6.0',
    ...(oneVersion ? { one: oneVersion } : {}),
  }

  function wrap(code: string, backgroundWorkers: Record<string, string>) {
    const modules = [...hostModules].sort()
    const ids = modules.map((_, index) => index + 1)
    // module 0 is the app's own entry, never a host module name: the tenant
    // replaces a module named for a host module with the host's instance
    const modulePaths: Record<string, string> = {
      0: HOSTED_ENTRY_MODULE,
      ...Object.fromEntries(
        modules.map((name, index) => [
          ids[index],
          name === ONE_TENANT_HOST_MODULE || name.startsWith(PEACH_CORE_ABI_PREFIX + '/')
            ? name
            : 'node_modules/' + name,
        ]),
      ),
    }
    const logicalSpecifiers: Record<string, string[]> = Object.fromEntries(
      modules.map((name, index) => [ids[index], [name]]),
    )
    const runtimePackages = [
      ONE_TENANT_HOST_MODULE,
      'react-native-safe-area-context',
      'react-native-ios-context-menu',
    ]
    const configFooter = `\nglobalThis.__peachBundleConfig=${safeFooterJson({
      config: { jsEngine: 'jsc' },
      runtimePackages,
    })};`
    const modulePathsFooter = `\nglobalThis.__sootsimModulePaths=${safeFooterJson({
      version: 2,
      identitySource: 'contrast-bundler',
      modulePaths,
      logicalSpecifiers,
    })};`
    const body = `globalThis.__DEV__=false;
${!development && URL.canParse(server) ? `globalThis.__oneServerURL=${JSON.stringify(server)};\n` : ''}globalThis.__METRO_GLOBAL_PREFIX__="";
${METRO_HOSTED_RUNTIME}
${modules.map((name, index) => `__d(function(g,r,i,a,m){m.exports=g.__peach_kit_modules[${JSON.stringify(name)}];},${ids[index]},[]);`).join('\n')}
__d(function(g,r,i,a,m,e,d){
  const __onePeachHostModules = g.__onePeachHostModules = Object.assign(Object.create(g.__peach_kit_modules ?? null), Object.fromEntries(${JSON.stringify(modules)}.map((name,index)=>[name,r(d[index])])));
  for (const name of Object.keys(__onePeachHostModules)) if (!__onePeachHostModules[name]) throw new Error('Missing Peach host module: '+name);
  const __onePeachBackgroundWorkers = g.__onePeachBackgroundWorkers = ${JSON.stringify(backgroundWorkers)};
${code}
if (g.__oneNativeHost) g.__oneNativeHost.nativeRevision = ${JSON.stringify(HOSTED_NATIVE_REVISION)};
},0,${JSON.stringify(ids)});
__r(0);${configFooter}${modulePathsFooter}`
    const versioned = insertPackageVersionsFooter(body, versions)
    return identity ? insertNativeAppIdentityFooter(versioned, identity) : versioned
  }

  return {
    app,
    files,
    origin,
    server,
    wrap,
    regenerate: async () => writeEntry(await generateApp()),
    input: {
      root,
      output,
      entry,
      appEntry: app.entry,
      bun: options.bun,
      platform,
      routerRoot: app.routerRoot,
      oneOptions: app.options,
      linkedSwiftRoutes: false,
      dependencyRoot: options.dependencyRoot,
      host,
      assetUrl: moduleAsset,
    },
  }
}

// the shipped build of a hosted app: every route compiled in, no dev server
export async function buildPeachHostedRelease(options: HostedPeachReleaseOptions) {
  const compile = await prepareHostedCompile(options, false)
  const release = await buildCoreAppRelease(compile.input)
  pruneUnusedSdkFacadeGlobals(release.aot.modules)
  const code = await bundleReleaseAot(release.aot)
  const backgroundWorkers: Record<string, string> = {}
  for (const [name, contents] of release.workerEntries ?? []) {
    const path =
      '/__peach/one-core/' + createHash('sha256').update(contents).digest('hex') + '.js'
    compile.files.set(path, new Blob([contents], { type: 'text/javascript' }))
    backgroundWorkers[name] = compile.origin + path
  }
  const { native, router, web } = compile.app.options
  const { pages } = compile.app.projectRoutes.scan({
    platform: compile.input.platform,
    native: true,
    ignored: router?.ignoredRouteFiles,
    defaultMode: web?.defaultRenderMode,
  }).manifest
  const staticPages = pages.filter(
    ({ mode, slot, intercept, segments }) =>
      mode === 'ssg' &&
      !slot &&
      !intercept &&
      !segments.some((segment) => segment.kind === 'notFound' || 'optional' in segment),
  )
  return {
    code: compile.wrap(code, backgroundWorkers),
    files: compile.files,
    server: compile.server,
    // what a static page and an image in public/ read from that server
    serverPaths: new Set([
      ...nativePublicFiles(compile.input.root, (native && native.public) ?? true).map(
        ({ path }) => encodeURI(path),
      ),
      ...staticPages.map(({ segments }) =>
        loaderRequestPath({
          pathname: publicPath(segments),
          cacheKey: '0',
          native: true,
        }),
      ),
    ]),
    inputs: release.aot.modules.map((module) => module.id),
  }
}

export async function createPeachDevBundle(options: HostedPeachDevOptions) {
  const compile = await prepareHostedCompile(options, true)
  const engine = await createCoreAppDevEngine({
    ...compile.input,
    define: { 'process.env.NODE_ENV': '"production"', __DEV__: 'false' },
    serverUrl: options.serverUrl,
    hotPath: options.hotPath,
    deferredRouteUrl: options.deferredRouteUrl,
    onUpdate: options.onUpdate,
  })

  async function getBundle() {
    const bundle = await engine.getBundle()
    return {
      code: compile.wrap(bundle.code, {}),
      files: compile.files,
      revision: bundle.revision,
      nativeRevision: HOSTED_NATIVE_REVISION,
      swiftInputs: undefined,
    }
  }

  return {
    files: compile.files,
    revision: () => engine.revision(),
    getBundle,
    async routeBundle(
      nativeRevision: string | null,
      ...args: Parameters<typeof engine.routeBundle>
    ) {
      const route = await engine.routeBundle(...args)
      if (!route || 'stale' in route) return route
      const current = await engine.revision()
      if (
        route.revision.epoch !== current.epoch ||
        route.revision.sequence !== current.sequence ||
        (nativeRevision !== null && nativeRevision !== HOSTED_NATIVE_REVISION)
      ) {
        return { stale: current }
      }
      return route
    },
    regenerate: compile.regenerate,
    close: () => engine.close(),
  }
}
