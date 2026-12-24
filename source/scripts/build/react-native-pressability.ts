import { createHash, randomUUID } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  realpathSync,
  renameSync,
  rmSync,
  statSync,
  utimesSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { homedir } from 'node:os'
import { dirname, join, relative, resolve } from 'node:path'
import { resolveFlowSyntax, stripFlowSource } from '@one/bundler/flow-syntax'
// compile installed upstream JS for browser workers and direct headless execution.
import { build } from 'esbuild'
import {
  pressabilityTimerImports,
  resolvePressabilityNativeSeam,
} from '../../packages/peach-compat/src/pressability-native-seams'
import { compilerConfigInputs } from '../../packages/peachsim/scripts/compiler-config-inputs'
import {
  captureLoadedCompilerInputs,
  captureResolutionInputs,
  contentHash,
  fileHash,
  isLibraryInputsRecord,
  libraryCompilerInputs,
  libraryCompilerOverride,
  libraryLookupDirectories,
  requireBuildInputsCurrent,
  type LibraryInputsRecord,
} from '../../packages/peachsim/scripts/library-inputs'
import { captureProofResolutionDirectories } from '../../packages/peachsim/scripts/proof-resolution-inputs.ts'
import { isRecord } from '../../src/helpers/objectGuards'
import { isReactNativeFlowSource } from './react-native-flow-source'

const root = resolve(import.meta.dirname, '../..')
const require = createRequire(import.meta.url)
const packageRoot = resolve(root, 'packages/peach-compat')
const coreOutfile = resolve(packageRoot, 'dist-pressability/core.mjs')
const outfile = resolve(packageRoot, 'dist-pressability/upstream.mjs')
const performanceOutfile = resolve(packageRoot, 'dist-pressability/performance.mjs')
const stamp = resolve(packageRoot, 'dist-pressability/inputs.json')
const rnRoot = dirname(require.resolve('react-native/package.json'))
const entries = {
  'react-native/Libraries/Components/ActivityIndicator/ActivityIndicator.js': resolve(
    rnRoot,
    'Libraries/Components/ActivityIndicator/ActivityIndicator.js',
  ),
  'react-native/Libraries/Pressability/Pressability.js':
    require.resolve('react-native/Libraries/Pressability/Pressability.js'),
  'react-native/Libraries/Pressability/usePressability.js':
    require.resolve('react-native/Libraries/Pressability/usePressability.js'),
  'react-native/Libraries/Pressability/PressabilityDebug.js': resolve(
    rnRoot,
    'Libraries/Pressability/PressabilityDebug.js',
  ),
  'react-native/Libraries/vendor/emitter/EventEmitter.js': resolve(
    rnRoot,
    'Libraries/vendor/emitter/EventEmitter.js',
  ),
  'react-native/Libraries/Components/ScrollView/ScrollViewContext.js': resolve(
    rnRoot,
    'Libraries/Components/ScrollView/ScrollViewContext.js',
  ),
  'react-native/Libraries/NativeComponent/ViewConfigIgnore.js': resolve(
    rnRoot,
    'Libraries/NativeComponent/ViewConfigIgnore.js',
  ),
  'react-native/Libraries/Utilities/codegenNativeCommands.js': resolve(
    rnRoot,
    'Libraries/Utilities/codegenNativeCommands.js',
  ),
  'react-native/Libraries/Core/registerCallableModule.js': resolve(
    rnRoot,
    'Libraries/Core/registerCallableModule.js',
  ),
  'react-native/Libraries/Image/AssetSourceResolver.js': resolve(
    rnRoot,
    'Libraries/Image/AssetSourceResolver.js',
  ),
  'react-native/Libraries/Renderer/shims/ReactNativeViewConfigRegistry.js': resolve(
    rnRoot,
    'Libraries/Renderer/shims/ReactNativeViewConfigRegistry.js',
  ),
  'react-native/Libraries/NativeModules/specs/NativeSourceCode.js': resolve(
    rnRoot,
    'Libraries/NativeModules/specs/NativeSourceCode.js',
  ),
  'react-native/src/private/specs_DEPRECATED/modules/NativeStatusBarManagerAndroid.js':
    resolve(
      rnRoot,
      'src/private/specs_DEPRECATED/modules/NativeStatusBarManagerAndroid.js',
    ),
  'react-native/Libraries/Core/Devtools/getDevServer.js': resolve(
    rnRoot,
    'Libraries/Core/Devtools/getDevServer.js',
  ),
  'react-native/Libraries/ReactNative/AppContainer-dev.js': resolve(
    rnRoot,
    'Libraries/ReactNative/AppContainer-dev.js',
  ),
  'react-native/Libraries/ReactNative/AppContainer-prod.js': resolve(
    rnRoot,
    'Libraries/ReactNative/AppContainer-prod.js',
  ),
  'react-native/src/private/assets/AssetRegistry.js': resolve(
    rnRoot,
    'src/private/assets/AssetRegistry.js',
  ),
  'react-native/src/private/setup/setUpPerformance.js': resolve(
    rnRoot,
    'src/private/setup/setUpPerformance.js',
  ),
}
const compiler = libraryCompilerInputs(root)
const compilerOverride = libraryCompilerOverride()
// both builds use fixed defines and embed no ambient environment values.
const environmentDigest = contentHash('')
const HOST_CACHE_DIR = join(homedir(), '.cache/contrast-tasks/rn-pressability-v3')
const flow = resolveFlowSyntax(require)
const flowCompilerEntries = [flow.entry]

const baseDriverPaths = [
  import.meta.filename,
  resolve(import.meta.dirname, 'react-native-flow-source.ts'),
  resolve(root, 'packages/one-bundler/src/flowSyntax.ts'),
  resolve(root, 'packages/peach-compat/src/pressability-native-seams.ts'),
  resolve(root, 'packages/peachsim/scripts/library-inputs.ts'),
  resolve(root, 'packages/peachsim/scripts/proof-resolution-inputs.ts'),
  resolve(root, 'packages/peachsim/scripts/compiler-config-inputs.ts'),
  resolve(root, 'bun.lock'),
  ...compiler,
  ...flowCompilerEntries,
  ...Object.values(entries),
]
const driverInputs = Object.fromEntries(
  baseDriverPaths.map((path) => [path, fileHash(path)]),
)

function computeHostCacheKey(): string {
  const hash = createHash('sha256')
  hash.update(
    `v1\0${process.platform}-${process.arch}\0${compilerOverride ?? ''}\0${environmentDigest}\0`,
  )
  for (const path of baseDriverPaths) {
    hash.update(`${relative(root, path)}\0${driverInputs[path] ?? ''}\0`)
  }
  return hash.digest('hex')
}

function relocateRootPaths(
  text: string,
  fromRoot: string,
  fromRealRoot: string,
  toRoot: string,
  toRealRoot: string,
): string {
  let out = text
  const pairs: Array<[string, string]> = []
  if (fromRealRoot !== toRealRoot) pairs.push([fromRealRoot, toRealRoot])
  if (fromRoot !== toRoot) pairs.push([fromRoot, toRoot])
  pairs.sort((a, b) => b[0].length - a[0].length)
  for (const [src, dst] of pairs) {
    if (out.includes(src)) out = out.replaceAll(src, dst)
  }
  return out
}

function compileReactNativeFlow(source: string, path: string): string {
  const code = stripFlowSource(flow.parser, source).toString()
  captureLoadedCompilerInputs(flowCompilerEntries, driverInputs)
  if (!code) throw new Error(`Flow compilation produced no code: ${path}`)
  return code
}

export function isReactNativePressabilityCurrent(): boolean {
  try {
    const previous: unknown = JSON.parse(readFileSync(stamp, 'utf8'))
    if (
      isLibraryInputsRecord(previous) &&
      previous.compilerPlatform === `${process.platform}-${process.arch}` &&
      previous.compilerOverride === compilerOverride &&
      previous.environmentDigest === environmentDigest &&
      JSON.stringify(previous.compiler) === JSON.stringify(compiler) &&
      JSON.stringify(previous.entries) === JSON.stringify(entries) &&
      Object.entries(driverInputs).every(
        ([path, hash]) => previous.inputs[path] === hash,
      ) &&
      fileHash(coreOutfile) === previous.outputs[coreOutfile] &&
      fileHash(outfile) === previous.outputs[outfile] &&
      fileHash(performanceOutfile) === previous.outputs[performanceOutfile]
    ) {
      requireBuildInputsCurrent(previous, packageRoot)
      return true
    }
  } catch {
    return false
  }
  return false
}

export async function buildReactNativePressability(readOnly = false): Promise<void> {
  if (isReactNativePressabilityCurrent()) return
  if (readOnly) {
    process.exitCode = 3
    return
  }
  const hostKey =
    process.env.CONTRAST_NO_CHECK_CACHE === '1' ? null : computeHostCacheKey()
  const hostFile = hostKey ? join(HOST_CACHE_DIR, `${hostKey}.json`) : null
  if (hostFile && existsSync(hostFile)) {
    try {
      const cached: unknown = JSON.parse(readFileSync(hostFile, 'utf8'))
      if (
        isRecord(cached) &&
        typeof cached.root === 'string' &&
        typeof cached.realRoot === 'string' &&
        typeof cached.coreBase64 === 'string' &&
        typeof cached.upstreamBase64 === 'string' &&
        typeof cached.performanceSource === 'string' &&
        typeof cached.stampText === 'string'
      ) {
        const currentRealRoot = realpathSync(root)
        const relocatedStamp = relocateRootPaths(
          cached.stampText,
          cached.root,
          cached.realRoot,
          root,
          currentRealRoot,
        )
        mkdirSync(dirname(outfile), { recursive: true })
        const perfTmp = `${performanceOutfile}.${randomUUID()}.tmp`
        writeFileSync(perfTmp, cached.performanceSource)
        renameSync(perfTmp, performanceOutfile)
        const coreTmp = `${coreOutfile}.${randomUUID()}.tmp`
        writeFileSync(coreTmp, Buffer.from(cached.coreBase64, 'base64'))
        renameSync(coreTmp, coreOutfile)
        const outTmp = `${outfile}.${randomUUID()}.tmp`
        writeFileSync(outTmp, Buffer.from(cached.upstreamBase64, 'base64'))
        renameSync(outTmp, outfile)
        const stampTmp = `${stamp}.${randomUUID()}.tmp`
        writeFileSync(stampTmp, relocatedStamp)
        renameSync(stampTmp, stamp)
        if (isReactNativePressabilityCurrent()) {
          const now = new Date()
          try {
            utimesSync(hostFile, now, now)
          } catch {
            void 0
          }
          return
        }
      }
    } catch {
      rmSync(hostFile, { force: true })
    }
  }
  mkdirSync(dirname(outfile), { recursive: true })
  const snapshot: LibraryInputsRecord = {
    version: 2,
    compiler,
    compilerOverride,
    environmentDigest,
    compilerPlatform: `${process.platform}-${process.arch}`,
    lookupDirectories: [
      ...libraryLookupDirectories(
        root,
        Object.keys(entries),
        compiler[0],
        compilerOverride,
      ),
    ],
    entries,
    inputs: { ...driverInputs },
    directories: {},
    outputs: {},
  }
  for (const directory of snapshot.lookupDirectories)
    captureResolutionInputs(directory, packageRoot, snapshot)
  for (const path of Object.keys(driverInputs))
    captureResolutionInputs(dirname(path), packageRoot, snapshot)
  for (const path of await compilerConfigInputs(
    [resolve(root, 'pressability-entry.js')],
    { packageRoot, snapshot },
  ))
    snapshot.inputs[path] = fileHash(path)
  const buildUpstreamEsm = (contents: string, targetOutfile: string) =>
    build({
      absWorkingDir: root,
      stdin: { contents, resolveDir: root },
      outfile: targetOutfile,
      write: false,
      bundle: true,
      format: 'esm',
      platform: 'browser',
      sourcemap: false,
      external: ['react', '@peach/compat/rn-upstream-seams'],
      define: { 'process.env.NODE_ENV': '"production"', __DEV__: 'false' },
      plugins: [
        {
          name: 'peach-pressability-native-boundaries',
          setup(builder) {
            builder.onResolve({ filter: /.*/ }, ({ path, importer, resolveDir }) => {
              if (resolveDir) captureResolutionInputs(resolveDir, packageRoot, snapshot)
              if (resolveDir && (path.startsWith('.') || path.startsWith('/')))
                captureResolutionInputs(
                  dirname(resolve(resolveDir, path)),
                  packageRoot,
                  snapshot,
                )
              const seam = resolvePressabilityNativeSeam(path, importer)
              return seam ? { path: seam, namespace: 'peach-host-seam' } : null
            })
            builder.onLoad(
              { filter: /.*/, namespace: 'peach-host-seam' },
              ({ path }) => ({
                contents: path,
                loader: 'js',
              }),
            )
            builder.onLoad(
              { filter: /\.[cm]?js$|\.json$/, namespace: 'file' },
              async ({ path }) => {
                const source = readFileSync(path, 'utf8')
                snapshot.inputs[path] = contentHash(source)
                captureResolutionInputs(dirname(path), packageRoot, snapshot)
                if (!isReactNativeFlowSource(path))
                  return {
                    contents: source,
                    loader: path.endsWith('.json') ? 'json' : 'js',
                    resolveDir: dirname(path),
                  }
                return {
                  contents: compileReactNativeFlow(
                    pressabilityTimerImports(path) + source,
                    path,
                  ),
                  loader: 'jsx',
                  resolveDir: resolve(path, '..'),
                }
              },
            )
          },
        },
      ],
    })
  const [coreResult, result] = await Promise.all([
    buildUpstreamEsm(
      `export { default } from ${JSON.stringify(entries['react-native/Libraries/Pressability/Pressability.js'])};
export { default as usePressability } from ${JSON.stringify(entries['react-native/Libraries/Pressability/usePressability.js'])};
export * as ScrollViewContext from ${JSON.stringify(entries['react-native/Libraries/Components/ScrollView/ScrollViewContext.js'])};
export { default as codegenNativeCommands } from ${JSON.stringify(entries['react-native/Libraries/Utilities/codegenNativeCommands.js'])};`,
      coreOutfile,
    ),
    buildUpstreamEsm(
      `export * as PressabilityDebug from ${JSON.stringify(entries['react-native/Libraries/Pressability/PressabilityDebug.js'])};
export { default as EventEmitter } from ${JSON.stringify(entries['react-native/Libraries/vendor/emitter/EventEmitter.js'])};
export * as ViewConfigIgnore from ${JSON.stringify(entries['react-native/Libraries/NativeComponent/ViewConfigIgnore.js'])};
export { default as registerCallableModule } from ${JSON.stringify(entries['react-native/Libraries/Core/registerCallableModule.js'])};`,
      outfile,
    ),
  ])
  const coreOutput = coreResult.outputFiles?.[0]
  if (!coreOutput) throw new Error('Pressability core compilation produced no output')
  const output = result.outputFiles?.[0]
  if (!output) throw new Error('Pressability compilation produced no output')
  async function compileUpstreamIife(
    entryPoint: string,
    globalName: string,
    virtualModules: Record<string, string> = {},
    development = false,
  ): Promise<string> {
    const built = await build({
      absWorkingDir: root,
      entryPoints: [entryPoint],
      write: false,
      bundle: true,
      format: 'iife',
      globalName,
      platform: 'browser',
      sourcemap: false,
      define: {
        'process.env.NODE_ENV': development ? '"development"' : '"production"',
        __DEV__: String(development),
        'window.__REACT_DEVTOOLS_GLOBAL_HOOK__': 'undefined',
      },
      plugins: [
        {
          name: `peach-upstream-iife-${globalName}`,
          setup(builder) {
            for (const [pattern, contents] of Object.entries(virtualModules)) {
              const ns = `virtual-${globalName}-${pattern}`
              builder.onResolve({ filter: new RegExp(pattern) }, () => ({
                path: pattern,
                namespace: ns,
              }))
              builder.onLoad({ filter: /.*/, namespace: ns }, () => ({
                contents,
                loader: 'js',
              }))
            }
            builder.onLoad(
              { filter: /\.[cm]?js$|\.json$/, namespace: 'file' },
              async ({ path }) => {
                const source = readFileSync(path, 'utf8')
                snapshot.inputs[path] = contentHash(source)
                captureResolutionInputs(dirname(path), packageRoot, snapshot)
                if (!isReactNativeFlowSource(path))
                  return {
                    contents: source,
                    loader: path.endsWith('.json') ? 'json' : 'js',
                  }
                return {
                  contents: compileReactNativeFlow(source, path),
                  loader: 'jsx',
                  resolveDir: dirname(path),
                }
              },
            )
          },
        },
      ],
    })
    const file = built.outputFiles?.[0]
    if (!file)
      throw new Error(`Upstream compilation produced no output for ${globalName}`)
    return file.text
  }
  const componentModules = {
    '(^|/)View/View$': 'export default rn.View;',
    'StyleSheet/StyleSheet$': 'export default rn.StyleSheet;',
    RootTag$:
      'export const RootTagContext = rn.RootTagContext; export const createRootTag = (tag) => tag;',
    '^react$':
      'export const { createElement, Fragment, useCallback, useEffect, useRef, useState } = react;',
  }
  const [
    viewConfigIife,
    sourceCodeIife,
    statusBarAndroidIife,
    devServerIife,
    appContainerProdIife,
    appContainerDevIife,
    activityIndicatorIife,
    assetRegistryIife,
    assetSourceResolverIife,
  ] = await Promise.all([
    compileUpstreamIife(
      entries['react-native/Libraries/Renderer/shims/ReactNativeViewConfigRegistry.js'],
      'upstreamViewConfigRegistry',
    ),
    compileUpstreamIife(
      entries['react-native/Libraries/NativeModules/specs/NativeSourceCode.js'],
      'upstreamNativeSourceCode',
      {
        TurboModuleRegistry$:
          'export const getEnforcing = (name) => resolveEnforcing(name);',
      },
    ),
    compileUpstreamIife(
      entries[
        'react-native/src/private/specs_DEPRECATED/modules/NativeStatusBarManagerAndroid.js'
      ],
      'upstreamNativeStatusBarManagerAndroid',
      {
        TurboModuleRegistry$:
          'export const getEnforcing = (name) => resolveEnforcing(name);',
      },
    ),
    compileUpstreamIife(
      entries['react-native/Libraries/Core/Devtools/getDevServer.js'],
      'upstreamGetDevServer',
      { NativeSourceCode$: 'export default nativeSourceCode;' },
    ),
    compileUpstreamIife(
      entries['react-native/Libraries/ReactNative/AppContainer-prod.js'],
      'upstreamAppContainerProd',
      componentModules,
    ),
    compileUpstreamIife(
      entries['react-native/Libraries/ReactNative/AppContainer-dev.js'],
      'upstreamAppContainerDev',
      {
        ...componentModules,
        RCTDeviceEventEmitter$: 'export default rn.DeviceEventEmitter;',
        // peach does not mount react native's devtools surfaces in the guest.
        '(Inspector|ReactDevToolsOverlay|DebuggingOverlay|LogBoxNotificationContainer)$':
          'export default () => null;',
        useSubscribeToDebuggingOverlayRegistry$: 'export default () => {};',
        useExternalInspection$:
          'export default () => ({ externalInspectingEnabled: false });',
        ReactNativeStyleAttributes$: 'export default {};',
        flattenStyle$: 'export default rn.StyleSheet.flatten;',
      },
      true,
    ),
    compileUpstreamIife(
      entries['react-native/Libraries/Components/ActivityIndicator/ActivityIndicator.js'],
      'upstreamActivityIndicator',
      {
        ...componentModules,
        'Utilities/Platform$': 'export default rn.Platform;',
        ActivityIndicatorViewNativeComponent$: 'export default rn.ActivityIndicator;',
        'ProgressBarAndroid/ProgressBarAndroid$': 'export default rn.ProgressBarAndroid;',
      },
    ),
    compileUpstreamIife(
      entries['react-native/src/private/assets/AssetRegistry.js'],
      'upstreamAssetRegistry',
    ),
    compileUpstreamIife(
      entries['react-native/Libraries/Image/AssetSourceResolver.js'],
      'upstreamAssetSourceResolver',
      {
        'Utilities/Platform$': 'export default Platform;',
        'Utilities/PixelRatio$': 'export default PixelRatio;',
      },
    ),
  ])
  const coreCombined = `${coreOutput.text}
export function createAssetRegistry() {
${assetRegistryIife}
  return upstreamAssetRegistry.AssetRegistry;
}
`
  const upstreamCombined = `export { default, usePressability, ScrollViewContext, codegenNativeCommands, createAssetRegistry } from "./core.mjs";
${output.text}
export function createReactNativeViewConfigRegistry(lease) {
${viewConfigIife}
  const reg = {
    customBubblingEventTypes: upstreamViewConfigRegistry.customBubblingEventTypes,
    customDirectEventTypes: upstreamViewConfigRegistry.customDirectEventTypes,
    register(name, callback) {
      lease.assertLive();
      return upstreamViewConfigRegistry.register(name, callback);
    },
    get(name) {
      lease.assertLive();
      return upstreamViewConfigRegistry.get(name);
    },
  };
  return { ...reg, default: reg };
}
export function createNativeSourceCode(resolveEnforcing) {
${sourceCodeIife}
  return upstreamNativeSourceCode.default;
}
export function createNativeStatusBarManagerAndroid(resolveEnforcing) {
${statusBarAndroidIife}
  return upstreamNativeStatusBarManagerAndroid.default;
}
export function createGetDevServer(nativeSourceCode) {
${devServerIife}
  return upstreamGetDevServer.default;
}
export function createActivityIndicator(react, rn) {
${activityIndicatorIife}
  return upstreamActivityIndicator.default;
}
export function createAppContainer(react, rn, development) {
  if (development) {
${appContainerDevIife}
    return upstreamAppContainerDev.default;
  }
${appContainerProdIife}
  return upstreamAppContainerProd.default;
}
export function createAssetSourceResolver(Platform, PixelRatio) {
${assetSourceResolverIife}
  return upstreamAssetSourceResolver.default;
}
import { Platform as __peachPlatform, PixelRatio as __peachPixelRatio } from "@peach/compat/rn-upstream-seams";
export const AssetSourceResolver = /* @__PURE__ */ createAssetSourceResolver(__peachPlatform, __peachPixelRatio);
`
  // each evaluation gets upstream's own fresh module caches and globals. only
  // the native TurboModule lookup is supplied by the tenant.
  const performanceResult = await build({
    absWorkingDir: root,
    entryPoints: [entries['react-native/src/private/setup/setUpPerformance.js']],
    outfile: performanceOutfile,
    write: false,
    bundle: true,
    format: 'iife',
    globalName: 'upstreamPerformance',
    platform: 'browser',
    sourcemap: false,
    define: { 'process.env.NODE_ENV': '"production"', __DEV__: 'false' },
    plugins: [
      {
        name: 'peach-performance-native-boundary',
        setup(builder) {
          builder.onResolve({ filter: /TurboModuleRegistry$/ }, () => ({
            path: 'native-performance-registry',
            namespace: 'native-performance',
          }))
          builder.onLoad({ filter: /.*/, namespace: 'native-performance' }, () => ({
            contents: 'export const getEnforcing = name => nativeModules.get(name);',
          }))
          builder.onLoad(
            { filter: /\.[cm]?js$|\.json$/, namespace: 'file' },
            async ({ path }) => {
              const source = readFileSync(path, 'utf8')
              snapshot.inputs[path] = contentHash(source)
              captureResolutionInputs(dirname(path), packageRoot, snapshot)
              if (!isReactNativeFlowSource(path))
                return {
                  contents: source,
                  loader: path.endsWith('.json') ? 'json' : 'js',
                }
              return {
                contents: compileReactNativeFlow(source, path),
                loader: 'js',
                resolveDir: dirname(path),
              }
            },
          )
        },
      },
    ],
  })
  const performanceOutput = performanceResult.outputFiles?.[0]
  if (!performanceOutput) throw new Error('Performance compilation produced no output')
  const performanceSource = `export function installPerformanceGlobals(nativeModules) {\n${performanceOutput.text}\nupstreamPerformance.default();\n}\n`
  for (const [path, hash] of Object.entries(driverInputs))
    if (!(path in snapshot.inputs)) snapshot.inputs[path] = hash
  for (const path of Object.keys(driverInputs))
    captureResolutionInputs(dirname(path), packageRoot, snapshot)
  requireBuildInputsCurrent(snapshot, packageRoot)
  snapshot.outputs[performanceOutfile] = contentHash(performanceSource)
  const performanceTemporary = `${performanceOutfile}.${randomUUID()}.tmp`
  writeFileSync(performanceTemporary, performanceSource)
  renameSync(performanceTemporary, performanceOutfile)
  snapshot.outputs[coreOutfile] = contentHash(coreCombined)
  const coreTemporary = `${coreOutfile}.${randomUUID()}.tmp`
  writeFileSync(coreTemporary, coreCombined)
  renameSync(coreTemporary, coreOutfile)
  snapshot.outputs[outfile] = contentHash(upstreamCombined)
  const temporary = `${outfile}.${randomUUID()}.tmp`
  writeFileSync(temporary, upstreamCombined)
  renameSync(temporary, outfile)
  const stampText =
    JSON.stringify({
      ...snapshot,
      proofResolutions: captureProofResolutionDirectories(root, [
        ...Object.keys(snapshot.inputs),
        ...Object.keys(snapshot.directories),
      ]),
    }) + '\n'
  const temporaryStamp = `${stamp}.${randomUUID()}.tmp`
  writeFileSync(temporaryStamp, stampText)
  renameSync(temporaryStamp, stamp)
  if (hostFile) {
    const hostTmp = `${hostFile}.${process.pid}.${randomUUID()}.tmp`
    try {
      mkdirSync(HOST_CACHE_DIR, { recursive: true })
      writeFileSync(
        hostTmp,
        JSON.stringify({
          root,
          realRoot: realpathSync(root),
          coreBase64: Buffer.from(coreCombined).toString('base64'),
          upstreamBase64: Buffer.from(upstreamCombined).toString('base64'),
          performanceSource,
          stampText,
        }),
      )
      renameSync(hostTmp, hostFile)
      const entriesList = readdirSync(HOST_CACHE_DIR)
        .filter((name) => /^[a-f0-9]{64}\.json$/.test(name))
        .flatMap((name) => {
          const entryPath = join(HOST_CACHE_DIR, name)
          const stat = statSync(entryPath, { throwIfNoEntry: false })
          return stat?.isFile() ? [{ path: entryPath, mtimeMs: stat.mtimeMs }] : []
        })
        .sort((left, right) => right.mtimeMs - left.mtimeMs)
      for (const stale of entriesList.slice(12)) {
        rmSync(stale.path, { force: true })
      }
    } catch {
      rmSync(hostTmp, { force: true })
    }
  }
}

if (import.meta.main) await buildReactNativePressability(process.argv.includes('--check'))
