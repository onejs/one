import { nativeSubpaths } from '../../one-v3/src/build/subpaths'
import type { Platform, ResolutionOverrides, ResolverOptions } from './types.ts'

export const ONE_V3_FRAMEWORK = 'one'
export const ONE_V3_FRAMEWORK_SOURCE = 'packages/one-v3'
export const ONE_V3_REACT_DOM = 'packages/one-runtime/src/web/react-dom.ts'
export const ONE_PEACH_TENANT_HOST_MODULE = 'peachsim/one-tenant'
export const PEACH_CORE_ABI_HOST_PREFIX = 'peach-core-abi'
// installed by the tenant and swift mount before the app bundle runs
export const PEACH_PREVIEW_HOST_MODULES = [
  'peach-kit',
  'peach-kit/runtime',
  'peach-kit/ui',
  'peachsim/swift',
  'peachsim/kotlin-source',
  ONE_PEACH_TENANT_HOST_MODULE,
] as const
// the engine's own host modules: the runtime is their install
export const ENGINE_HOST_PACKAGES: ReadonlySet<string> = new Set([
  'peach-kit',
  'peachsim',
  PEACH_CORE_ABI_HOST_PREFIX,
])
export const ONE_V3_PREVIEW_PACKAGES = [
  ONE_V3_FRAMEWORK,
  '@one/route-manifest',
  '@one/bundler',
] as const

export const ONE_V3_PEACH_GLOBALS_FILES = [
  'core-status.ts',
  'flatten-style.ts',
  'observe-drawing.ts',
  'row-pool.ts',
] as const

export const ONE_V3_PEACH_GLOBALS_DIRS = ['browser-webgpu'] as const

// `one` 1.x and 2.x are One 2; the framework is unversioned in the workspace and
// publishes past every major the npm name already holds.
export function isOneFramework(name: unknown, version: unknown): boolean {
  return (
    name === ONE_V3_FRAMEWORK && typeof version === 'string' && !/^[12]\./.test(version)
  )
}

// projects saved before the framework took the name `one` still alias its old name
export function oneV3DependencyRange(specifier: string | undefined): string | undefined {
  return /^workspace:(?:@one-v3\/framework@)?(.+)$/.exec(specifier ?? '')?.[1]
}

// One v3 bundles React and scheduler inside `one`, so One v3 projects may
// import them without listing them in package.json.
export function oneV3BundledPackageVersions(
  declared: Record<string, string>,
): Record<string, string> {
  if (oneV3DependencyRange(declared.one) === undefined) return {}
  const react = declared.react ?? 'catalog:*'
  return {
    react,
    'react-dom': declared['react-dom'] ?? react,
    scheduler: declared.scheduler ?? 'catalog:*',
  }
}

export function oneV3NativeResolver(
  projectRoot: string,
  platform: 'ios' | 'android',
): Partial<ResolverOptions> & Pick<ResolverOptions, 'unstable_conditionNames'> {
  const modules = `${projectRoot}/node_modules`
  const framework = `${modules}/${ONE_V3_FRAMEWORK}/${ONE_V3_FRAMEWORK_SOURCE}`
  const reactDOM = `${modules}/${ONE_V3_FRAMEWORK}/${ONE_V3_REACT_DOM}`
  const appModule =
    platform === 'android'
      ? `${framework}/src/app/app.ui.android.ts`
      : `${framework}/src/app/app.platform.ios.ts`
  return {
    oneV3: true,
    // the iOS preview runs the plain One entry and resolves packages as the device does.
    ...(platform === 'ios'
      ? {
          mainFields: ['browser', 'module', 'main'],
          unstable_conditionNames: ['one-native', 'source'],
        }
      : { unstable_conditionNames: ['one-native', 'react-native'] }),
    specifierAliases: {
      one: { specifier: appModule, esm: true },
      'one/jsx-runtime': { specifier: `${framework}/src/jsx-runtime.ts`, esm: true },
      'one/jsx-dev-runtime': {
        specifier: `${framework}/src/jsx-dev-runtime.ts`,
        esm: true,
      },
      'react-dom': { specifier: reactDOM, esm: true, exceptImporter: reactDOM },
      ...Object.fromEntries(
        Object.entries(nativeSubpaths(platform)).map(([specifier, file]) => [
          specifier,
          { specifier: `${framework}/${file}`, esm: true },
        ]),
      ),
      'one/markdown': {
        specifier: `${framework}/src/markdown/index.${platform}.ts`,
        esm: true,
      },
      'one/style': { specifier: `${framework}/src/style/index.ts`, esm: true },
      ...(platform === 'ios'
        ? {
            'one/ios-runtime': {
              specifier: `${framework}/src/platform/sdk/iosRuntime.ui.ios.ts`,
              esm: true,
            },
            'one/crypto': {
              specifier: `${framework}/src/platform/crypto/index.plain.ios.ts`,
              esm: true,
            },
          }
        : {
            'one/android/back': {
              specifier: `${framework}/src/platform/back.android.ts`,
              esm: true,
            },
          }),
      '@one/bundler/request-context': {
        specifier: `${modules}/@one/bundler/src/clientRequestContext.ts`,
        esm: true,
      },
    },
    overrides: {
      absorbedPackages: {},
      fromProjectRoot: ['react', 'react-dom', 'scheduler'],
      emptySpecifiers: [
        '^node:async_hooks$',
        '_middleware.tsx?$',
        '\\.server(\\.[jt]sx?)?$',
      ],
      emptyResolvedPaths: ['\\.server\\.[jt]sx?$'],
      redirects: [],
    },
  }
}

export function nativeStyleModuleSource(path: string, css: string): string {
  return `const { registerNativeStylesheet } = require(${JSON.stringify(`${PEACH_CORE_ABI_HOST_PREFIX}/one/native-stylesheets`)});
registerNativeStylesheet(${JSON.stringify(path)}, ${JSON.stringify(css)}, 'css');
if (module.hot) module.hot.accept(() => {});
`
}

export function oneV3WebResolver(projectRoot: string): Partial<ResolverOptions> {
  const modules = `${projectRoot}/node_modules`
  const framework = `${modules}/${ONE_V3_FRAMEWORK}/${ONE_V3_FRAMEWORK_SOURCE}`
  const jsxRuntime = `${framework}/src/platform/web/jsx-runtime.ts`
  const jsxDevRuntime = `${framework}/src/platform/web/jsx-dev-runtime.ts`
  return {
    oneV3: true,
    specifierAliases: {
      'react/jsx-runtime': {
        specifier: jsxRuntime,
        esm: true,
        exceptImporter: jsxRuntime,
      },
      'react/jsx-dev-runtime': {
        specifier: jsxDevRuntime,
        esm: true,
        exceptImporter: jsxDevRuntime,
      },
      '@one/bundler/request-context': {
        specifier: `${modules}/@one/bundler/src/clientRequestContext.ts`,
        esm: true,
      },
    },
    overrides: {
      absorbedPackages: {},
      fromProjectRoot: ['react', 'react-dom', 'scheduler'],
      emptySpecifiers: [
        '^node:async_hooks$',
        '_middleware.tsx?$',
        '\\.server(\\.[jt]sx?)?$',
      ],
      emptyResolvedPaths: ['\\.server\\.[jt]sx?$'],
      redirects: [],
    },
  }
}

const stringLiteral = /"(?:[^"\\]|\\.)*"/g

// the path and stylesheet a package artifact built with styleModuleSource carries
export function artifactStylesheet(code: string): { path: string; css: string } {
  const start = code.indexOf('registerNativeStylesheet(')
  const [path, css] = start < 0 ? [] : (code.slice(start).match(stringLiteral) ?? [])
  if (!path || !css) throw new Error('package stylesheet artifact names no stylesheet')
  return { path: JSON.parse(path), css: JSON.parse(css) }
}

export function styleModuleSource(path: string, css: string): string {
  return `if (typeof document === 'undefined') {
  const host = globalThis.__contrastHostModules && globalThis.__contrastHostModules[${JSON.stringify(`${PEACH_CORE_ABI_HOST_PREFIX}/one/native-stylesheets`)}];
  if (host) host.registerNativeStylesheet(${JSON.stringify(path)}, ${JSON.stringify(css)}, 'css');
} else {
  const id = ${JSON.stringify(`contrast-style:${path}`)};
  let sheet = document.getElementById(id);
  if (!sheet) {
    sheet = document.createElement('style');
    sheet.id = id;
    document.head.appendChild(sheet);
  }
  sheet.textContent = ${JSON.stringify(css)};
}
if (module.hot) module.hot.accept(() => {});
`
}

/**
 * One's published Metro resolver overrides, expressed as data.
 *
 * One ships these as a `resolveRequest` function
 * (`one/src/metro-config/buildOneMetroResolverOverrides.ts`) that its metro
 * config installs for every native bundle, so a One app under real Metro never
 * resolves without them. The ratified architecture executes no config, so the
 * same behavior is stated here the way `compile/packagePlugins.ts` states
 * One's published babel plugins: framework-published semantics carried as
 * data, applied by the consumers that build One apps. This is a boundary
 * call — the no-config-execution rule stays intact because nothing here runs
 * One's code; the drift risk is owned by
 * `test/upstream-sources.test.ts`, which runs One's real function and asserts
 * this table still reproduces it.
 *
 * The entries, with One's own reasons:
 * - `react-native-worklets` owns native singleton state, so every importer
 *   resolves the app root's copy.
 * - `.css`, `_middleware.tsx?`, and `*.server.*` never belong in a native
 *   bundle and resolve to the empty module. The patterns are One's verbatim,
 *   unescaped dot included.
 * - `react-native-svg` points native resolution at TS source whose value
 *   exports live in its compiled output; One redirects to `lib/commonjs`.
 *   Measured by E1: without this, 112 modules of `src/*` TypeScript run where
 *   Metro runs the 112 compiled `lib/commonjs/*` modules.
 */
export const ONE_METRO_RESOLVER_OVERRIDES: ResolutionOverrides = {
  absorbedPackages: {
    'react-native-safe-area-context': 'one/dist/esm/safe-area-context/index.native.js',
  },
  fromProjectRoot: ['react-native-worklets'],
  emptySpecifiers: ['\\.css$', '_middleware.tsx?$', '\\.server(\\.[jt]sx?)?$'],
  emptyResolvedPaths: ['\\.server\\.[jt]sx?$'],
  redirects: [
    {
      specifier: 'react-native-svg',
      whenResolvedIncludes: '/src/index.ts',
      replaceWith: '/lib/commonjs/index.js',
    },
  ],
}

/**
 * the same idea for a One app's WEB bundle. One's web builds go through vite,
 * so these mirror what One's own client environment does rather than a metro
 * config:
 * - `node:async_hooks` resolves to the empty module. babel's CJS transform
 *   hoists the `AsyncLocalStorage` require whose only caller was the
 *   eliminated SSR branch; One's vite plugin `one:remove-server-from-client`
 *   rewrites exactly this import away for its client environment.
 * - `.css`, `_middleware` and `*.server.*` stay out of a client bundle, as
 *   they do under One's vite client build. a dependency's stylesheet
 *   side-effect import therefore builds but ships no styles; the css bytes
 *   have no owner in the metro-format web path yet.
 * - a deep `react-native/Libraries/*` import (a native library's
 *   `codegenNativeComponent` spec, for one) resolves to the empty module, as
 *   vxrn's web alias and One's `one:redirect-rn-deep-imports` do: those paths
 *   do not exist in react-native-web. it is matched after the `react-native`
 *   alias rewrote it into react-native-web.
 */
export const ONE_WEB_RESOLVER_OVERRIDES: ResolutionOverrides = {
  absorbedPackages: {
    'react-native-safe-area-context': 'one/dist/esm/safe-area-context/index.mjs',
  },
  fromProjectRoot: [],
  emptySpecifiers: [
    '^node:async_hooks$',
    '/node_modules/react-native-web/Libraries/',
    '\\.css$',
    '_middleware.tsx?$',
    '\\.server(\\.[jt]sx?)?$',
  ],
  emptyResolvedPaths: [
    '\\.server\\.[jt]sx?$',
    // expo's dev-server client for a metro web page: a `/hot` HMR socket that
    // also forwards every console call to metro, a `/message` reload socket,
    // and a fast-refresh shim. it assumes the page's origin is the metro server
    // that served this bundle. a metro-format web bundle here is delivered by
    // the bundler that built it, and its refresh wiring is the runBeforeMainModule
    // refresh setup, so the client would only open sockets the host never
    // answers for a web page. it reaches the graph through `expo`'s web entry
    // (Expo.fx.web → winter/runtime), which any expo-* package pulls in.
    '/expo/(?:src|build)/async-require/setup\\.(?:ts|js)$',
  ],
  redirects: [],
}

// keep compiler-host environment variables out of project bundles.
export function oneBuildEnv(dev: boolean): Record<string, string | boolean> {
  return {
    MODE: dev ? 'development' : 'production',
    BASE_URL: '/',
    PROD: !dev,
    DEV: dev,
    // a client bundle, never a server render. that one is ours to state and
    // does not vary with dev.
    SSR: false,
  }
}

// platform environment for Metro-format guest bundles.
const ONE_PLATFORM_ENV: Record<'client' | 'ios' | 'android', Record<string, string>> = {
  client: {
    VITE_ENVIRONMENT: 'client',
    VITE_NATIVE: '',
    ONE_PLATFORM: 'web',
  },
  ios: {
    VITE_ENVIRONMENT: 'ios',
    VITE_NATIVE: '1',
    ONE_PLATFORM: 'ios',
    EXPO_OS: 'ios',
  },
  android: {
    VITE_ENVIRONMENT: 'android',
    VITE_NATIVE: '1',
    ONE_PLATFORM: 'android',
    EXPO_OS: 'android',
  },
}

export function oneImportMetaEnv(
  dev: boolean,
  platform: Platform,
): Record<string, string | boolean> {
  return {
    ...oneBuildEnv(dev),
    ...ONE_PLATFORM_ENV[
      platform === 'ios' ? 'ios' : platform === 'android' ? 'android' : 'client'
    ],
  }
}
