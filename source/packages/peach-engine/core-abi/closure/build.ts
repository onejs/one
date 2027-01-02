import { type ChildProcess, execFile, execFileSync, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  constants as fsConstants,
  copyFileSync,
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempDisposableSync,
  mkdtempSync,
  readFileSync,
  readdirSync,
  realpathSync,
  renameSync,
  rmSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { basename, dirname, join, relative, resolve, sep } from 'node:path'
import { fileURLToPath } from 'node:url'
import { brotliCompressSync, constants } from 'node:zlib'
import { bundleCoreApp } from '@one/native-engine/bundle-app'
import { build as esbuild } from 'esbuild'
import { enterOneBun } from '../../../../scripts/ops/one-v3-release/host-bun'
import { writeSwiftPackageArtifacts } from '../../../one-bundler/src/nativeSourceContract'
import { bunEngineRoot } from '../../../one-native-engine/src/bunEngine'
import {
  iosAppLinkSet,
  oneLinkSet as oneLinkGroupCatalog,
  oneLinkSetFile,
  oneServices,
} from '../../../one-native-engine/src/serviceGraph'
import { isNativeHeader, usdHeaders } from '../../scripts/canvaskit-build-utils'
import { split } from '../../scripts/canvaskit-text-data'
import {
  upstreamClientFlags,
  upstreamManifests,
  upstreamUnits,
} from '../../scripts/canvaskit-upstream'
import { androidClang } from '../android/sdk'
import {
  checkDeferredFrameworkBindings,
  linkDeferredAppleFramework,
} from '../apple/deferred-framework'
import { iosGameLibrary } from '../apple/gameLibraries'
import { linkAppleProgram } from '../apple/link'
import {
  readCoreABI,
  writeAppleRuntime,
  type AppleCompileKit,
  type AppleRuntimeGroupInputs,
} from '../apple/runtime'
import { buildAppleSwiftPMDependencies } from '../apple/swiftpm-deps'
import { appPackageInputs, appSwiftCompileFlags } from '../build/app-inputs'
import { coreModule } from '../build/core'
import {
  cppChecks,
  parseSanitize,
  sanitizerCompileFlags,
  sanitizerLinkFlags,
} from '../build/cpp-checks'
import { deferredNitroSources } from '../build/deferred-nitro'
import { hashFileBytes } from '../build/file-hash'
import { iosFleetObjects } from '../build/ios-fleet-objects'
import {
  iosHostLinkVariants,
  iosHostSources,
  isIOSHostVariantFlag,
} from '../build/ios-host-sources'
import { oneRuntimeSdkBindings, oneIosSdkBindings } from '../build/one-ios-sdk-bindings'
import { oneServiceSpecFiles, oneServicesModule } from '../build/one-services'
import { posthogIOSModule, posthogResources } from '../build/posthog'
import { storedModule } from '../build/store'
import { incrementalSwiftModule } from '../build/swift-incremental'
import { swiftModule } from '../build/swift-module'
import { drawingBindingSources } from '../drawing/binding-sources'
import { browserWebGpuEnums } from '../gpu/web/webgpu-enums'
import {
  appleNitroModules,
  nativePackageRoot,
  nitroPackageInputs,
  sqliteBuildInputs,
} from '../native/nitro-build'
import { nitroPackageModule } from '../native/nitro-package-module'
import { sdWebImageInputs } from '../native/sd-web-image'
import { layoutKeysInclude } from '../style/fields'
import {
  STAGE_WASM_BROTLI,
  TIER2_WASM_BROTLI,
  TIER3_WASM_BROTLI,
  TIER3_GPU_GLUE_BROTLI,
} from '../web/tier-budgets'
import { ktx2, physics } from '../world/libraries'
import {
  engineSources,
  peachSimulatorSources,
  riveClientSources,
  usdClientSources,
  isGuestEngineSource,
} from './engineSources'
import { engineExports, exportTableSource, undefinedWeakSymbols } from './exportTable'
import {
  iosDevHostReceipt,
  iosNativeLinkCache,
  iosNativeSourceKey,
} from './ios-native-link-cache'
import { bundleMetalLibraries } from './metal-libraries'
import { checkHostImports, formatHostImportGateFailure } from './native-gate'
import {
  builderHome,
  ensureNativeIncludeLink,
  nativeSkiaAndroidNdk,
  nativeSkiaArguments,
  nativeSkiaInputPrefixes,
  nativeSkiaLayoutKey,
  nativeSkiaLibraries,
  nativeSkiaTree,
  prepareNativeSkiaSource,
} from './nativeSkia'
import {
  createObjectCompiler,
  createSyntaxChecker,
  nativeBuildJobs,
  portablePaths,
  readWasmLinkCache,
  sharedClosureCacheDir,
  writeWasmLinkCache,
} from './objectCompiler'
import { bundlePdfHost, pdfHostFlags, pdfHostSources } from './pdfium'
import { skiaDrawingModules } from './skiaDrawingModules'
import { writeSkiaICUSources } from './skiaICU'
import { assertStandaloneSkiaInputs, wasmSkiaTree } from './wasmSkia'

const here = dirname(fileURLToPath(import.meta.url))
const native = resolve(here, '../../native')
const repo = resolve(native, '../../..')
const syntaxStarted = performance.now()
const rawArgs = process.argv.slice(2)
let sanitizeArg = process.env.PEACH_SANITIZE
let syntaxOnly = false
const syntaxChanged: string[] = []
const positional: string[] = []
for (let index = 0; index < rawArgs.length; ++index) {
  const arg = rawArgs[index]!
  if (arg.startsWith('--sanitize=')) sanitizeArg = arg.slice('--sanitize='.length)
  else if (arg === '--sanitize') sanitizeArg = rawArgs[++index] ?? ''
  else if (arg === '--syntax-only') syntaxOnly = true
  else if (arg.startsWith('--changed='))
    syntaxChanged.push(arg.slice('--changed='.length))
  else if (arg === '--changed') syntaxChanged.push(rawArgs[++index] ?? '')
  else positional.push(arg)
}
const sanitize = parseSanitize(sanitizeArg)
const mode = positional[0]
const windows = mode === 'native' && process.platform === 'win32'
const android = mode === 'android' || mode === 'android-x86_64'
if (
  mode !== 'native' &&
  mode !== 'wasm' &&
  mode !== 'webgpu' &&
  mode !== 'ios-simulator' &&
  mode !== 'ios' &&
  !android
)
  throw new Error(
    'expected native, wasm, webgpu, ios-simulator, ios, android or android-x86_64',
  )
if (sanitize && (mode === 'wasm' || mode === 'webgpu' || android || windows))
  throw new Error(
    `--sanitize=${sanitize} is supported only on native macOS/Linux/iOS builds`,
  )
const ios = mode === 'ios-simulator' || mode === 'ios'
const sanitizerLink = [
  ...sanitizerLinkFlags(sanitize, { noRtti: true }),
  // the instrumented ios host uses four personalities, beyond compact unwind's limit.
  ...(ios && sanitize === 'tsan' ? ['-Wl,-no_compact_unwind'] : []),
]
const sdk = mode === 'ios' ? 'iphoneos' : 'iphonesimulator'
const sdkPath = ios
  ? spawnSync('xcrun', ['--sdk', sdk, '--show-sdk-path'], {
      encoding: 'utf8',
    }).stdout.trim()
  : ''
const wasm = mode === 'wasm' || mode === 'webgpu'
const webgpu = mode === 'webgpu'
const port = process.env.PEACH_CLOSURE_WEBGPU_PORT ?? ''
if (webgpu && !port) throw new Error('webgpu needs PEACH_CLOSURE_WEBGPU_PORT')
const app = positional[1] ?? 'abi'
if (syntaxOnly && (mode !== 'native' || app !== 'simulator'))
  throw new Error('--syntax-only requires native simulator')
if (syntaxChanged.length > 0 && !syntaxOnly)
  throw new Error('--changed requires --syntax-only')
const wptTextHinting = positional[2] === '--wpt-text-hinting'
if (wptTextHinting && (mode !== 'wasm' || app !== 'abi'))
  throw new Error('--wpt-text-hinting requires wasm abi')
if (app === 'gestures') {
  if (mode !== 'wasm') throw new Error('gestures builds wasm only')
  const { buildGestures } = await import('./build-gestures')
  buildGestures()
  process.exit(0)
}
// abi exports the core for TypeScript clients; light uses the Skia-free presenter
if (
  app !== 'react' &&
  app !== 'abi' &&
  app !== 'library' &&
  app !== 'simulator' &&
  app !== 'stage' &&
  app !== 'light'
)
  throw new Error('expected react, abi, library, simulator, stage or light')
if (app === 'react' && !ios) throw new Error('react builds the iOS host')
const react = app === 'react'
const iosBuildStarted = performance.now()
let iosPhaseStarted = iosBuildStarted
function reportIOSPhase(phase: string, started?: number) {
  if (!react) return
  const now = performance.now()
  console.log(
    `iOS ${sdk}: ${phase} in ${((now - (started ?? iosPhaseStarted)) / 1000).toFixed(2)}s`,
  )
  if (started === undefined) iosPhaseStarted = now
}
const runtimeOut = process.env.PEACH_HOST_RUNTIME_OUT
// a runtime for react native apps: the same reusable build, compiled with
// the react native host instead of the plain one
const reactNativeRuntime =
  Boolean(runtimeOut) && process.env.PEACH_HOST_RUNTIME_REACT_NATIVE === '1'
if (runtimeOut && !react)
  throw new Error('Apple runtime packaging requires an iOS react build')
// the runtime lands in place by rename at the end of the build, which cannot replace a directory
if (runtimeOut && existsSync(runtimeOut))
  throw new Error('Remove the existing Apple runtime first: ' + runtimeOut)
const appPackages = appPackageInputs(process.env.PEACH_HOST_PACKAGES)
// library is the core with the whole engine beside it; simulator is the engine
// as the wasm simulator compiles it, with none of the core
const simulatorEngine = app === 'simulator'
const library = app === 'library' || simulatorEngine
const libraryUsesExports =
  simulatorEngine ||
  (!android &&
    process.platform === 'darwin' &&
    process.env.PEACH_CLOSURE_NO_EXPORTS !== '1')
const typedHostLibrary = library && !libraryUsesExports
if (library && wasm) throw new Error(app + ' builds native targets only')
if (windows && app !== 'library')
  throw new Error('Windows builds the native core library')
const devURL = process.env.PEACH_HOST_DEV_SERVER
  ? new URL(process.env.PEACH_HOST_DEV_SERVER)
  : null
if (devURL) devURL.pathname = '/native.bundle'
if (
  runtimeOut &&
  (devURL ||
    process.env.PEACH_HOST_PROJECT_ROOT ||
    process.env.PEACH_HOST_ENTRY ||
    process.env.PEACH_HOST_PACKAGES ||
    process.env.PEACH_HOST_SWIFT_SOURCES ||
    process.env.PEACH_HOST_OBJC_SOURCES)
)
  throw new Error('Apple runtime packaging requires an app-independent build')
const compiled = react && !devURL && !runtimeOut
if (react && !runtimeOut) await enterOneBun()
if (react)
  console.log(
    `iOS ${sdk}: ${compiled ? 'compile app graph and check native link cache' : devURL ? 'build dev-server host' : 'build reusable native runtime'}`,
  )
const entryMode = positional[2]
const inspect = entryMode === '--inspect'
if (
  devURL &&
  (!react || entryMode === 'compiled' || !['http:', 'https:'].includes(devURL.protocol))
)
  throw new Error(
    'PEACH_HOST_DEV_SERVER requires an http or https source-mode React host',
  )
if (entryMode && !wptTextHinting && (!react || (entryMode !== 'compiled' && !inspect)))
  throw new Error(
    'the react host accepts compiled or --inspect as its optional entry mode',
  )
if (inspect && (mode !== 'ios-simulator' || !devURL || !process.env.ONE_BUN_ENGINE_DIR))
  throw new Error(
    '--inspect requires a source-mode iOS simulator build and an inspector-enabled ONE_BUN_ENGINE_DIR',
  )
const appMain = process.env.PEACH_HOST_MAIN
if (
  appMain &&
  (runtimeOut || !react || !/\.(swift|mm?)$/.test(appMain) || !existsSync(appMain))
)
  throw new Error('PEACH_HOST_MAIN must name the iOS app entry source')
if (app === 'light' && !wasm) throw new Error('light builds wasm only')
if (app === 'abi' && !wasm && mode !== 'native')
  throw new Error('abi builds wasm or the native desktop harness')
const light = app === 'light'
const stage = app === 'stage'
if (stage && mode !== 'wasm') throw new Error('stage builds standalone wasm only')
const rasterAbi = mode === 'wasm' && (app === 'abi' || stage)
const nativeAbi = mode === 'native' && app === 'abi'
const standaloneAndroid = android && !simulatorEngine
const standaloneMac =
  typedHostLibrary && mode === 'native' && process.platform === 'darwin'
const directHostDispatch =
  !wasm && (process.env.PEACH_HOST_DIRECT_DISPATCH === '1' || standaloneMac || nativeAbi)
const standalonePaint =
  rasterAbi ||
  nativeAbi ||
  webgpu ||
  react ||
  standaloneAndroid ||
  (mode === 'native' && typedHostLibrary)
if (webgpu && app !== 'abi') throw new Error('webgpu builds the TypeScript ABI client')
if (wasm && !light)
  assertStandaloneSkiaInputs(
    process.env.PEACH_CLOSURE_SKIA,
    process.env.PEACH_CLOSURE_LIBS,
    webgpu ? port : undefined,
  )
const wasmTree = wasm ? wasmSkiaTree() : null
if (wasmTree && !process.env.PEACH_CLOSURE_SKIA)
  run('bash', [
    join(here, 'prepare-wasm.sh'),
    wasmTree.root,
    ...(light || process.env.PEACH_CLOSURE_LIBS ? ['--headers-only'] : []),
  ])
const engine = react ? join(await bunEngineRoot(`ios/${sdk}`), 'ios', sdk) : ''
const bunCompiler = react ? resolve(engine, '../../bun') : ''
const outputBase = resolve(
  process.env.PEACH_CLOSURE_OUT ?? join(repo, 'scripts/tmp/peach-core-closure'),
  mode,
)
mkdirSync(outputBase, { recursive: true })
const output = syntaxOnly ? mkdtempSync(join(outputBase, '.syntax-')) : outputBase
if (syntaxOnly) process.on('exit', () => rmSync(output, { recursive: true, force: true }))
if (windows && process.env.PEACH_WINDOWS_CACHED_CORE === 'true') {
  const archive = join(output, 'peach-core.lib')
  if (!statSync(archive, { throwIfNoEntry: false })?.isFile())
    throw new Error(`missing cached Windows core library ${archive}`)
  console.log(`using cached Windows core library ${archive}`)
  process.exit(0)
}
const bundle = join(
  output,
  ios ? (react ? 'PeachReactHost.app' : 'PeachCoreHost.app') : 'apk',
)
const hostProjectRoot = resolve(process.env.PEACH_HOST_PROJECT_ROOT ?? repo)
const oneApp =
  react && process.env.PEACH_HOST_PROJECT_ROOT && !process.env.PEACH_HOST_ENTRY
    ? await (
        await import('../../../one-v3/src/build/iosApp')
      ).generateIOSApp(hostProjectRoot, output, {
        moduleSource: compiled,
      })
    : undefined
const oneOptions =
  oneApp?.options ??
  (react &&
  process.env.PEACH_HOST_PROJECT_ROOT &&
  existsSync(join(hostProjectRoot, 'one.config.ts'))
    ? await (await import('@one/bundler/project-options')).loadOneOptions(hostProjectRoot)
    : undefined)
const nativeOptions = oneOptions?.native === false ? undefined : oneOptions?.native
const plainIOS =
  (Boolean(runtimeOut) && !reactNativeRuntime) || nativeOptions?.reactNative === false
// inline text shapes through core text only on apple native builds; elsewhere it uses skparagraph
const coreTextInline = !wasm && !android && process.platform === 'darwin'
const deferredAppSwiftPackages =
  compiled && plainIOS ? appPackages.deferredSwiftPackages : new Map<string, string[]>()
const deferredAppSwiftLinkFlags = new Set([...deferredAppSwiftPackages.values()].flat())
const manifest = nativeOptions?.app
const iosShell = ios
  ? await import('../../../one-v3/src/build/ios/iosAppShell')
  : undefined
if (manifest) iosShell?.validateIOSAppManifest(manifest)
const iosAppGroups = iosShell?.iosAppGroups(manifest) ?? []
const widgetSources = manifest && iosShell?.prepareIOSWidgetSources(manifest, output)
const intentPackages =
  manifest && iosShell?.prepareIOSAppIntentPackages(manifest, hostProjectRoot, output)
const headless =
  manifest && iosShell?.prepareIOSHeadlessServices(manifest, output, 'swift')
if (headless && (!oneApp || appMain))
  throw new Error('App Intents and background tasks require the generated One iOS host')
const requestedDeployment = manifest?.ios?.deploymentTarget
const minimumDeployment = react ? '18.0' : '17.0'
const iosDeploymentTarget =
  requestedDeployment && Number(requestedDeployment) >= Number(minimumDeployment)
    ? requestedDeployment
    : minimumDeployment
reportIOSPhase('load toolchain and app configuration')
const nativeImports =
  react && !runtimeOut
    ? await bundleCoreApp({
        root: hostProjectRoot,
        entry:
          process.env.PEACH_HOST_ENTRY ??
          oneApp?.entry ??
          join(dirname(here), 'ios/entry.ts'),
        bun: bunCompiler,
        output,
        compiled,
        bundleNativeAssets: true,
        platform: 'ios',
        routerRoot: oneApp?.routerRoot,
        oneOptions,
        moduleUpdates: oneApp?.moduleUpdates,
      })
    : {
        aot: undefined,
        moduleContract: undefined,
        nativeAssets: undefined,
        oneServices: runtimeOut
          ? oneServices()
              .map(({ name }) => name)
              .sort()
          : [],
        oneSdkFrameworks: runtimeOut
          ? (process.env.PEACH_HOST_RUNTIME_SDK_FRAMEWORKS ?? '')
              .split(',')
              .filter(Boolean)
          : [],
        oneSdkSelection: undefined,
        oneLinkSet: undefined,
        nitroPackages: [],
        reactNativeLibraries: [],
        swiftPackages: [],
        nitroImage: false,
        nitroWebImage: false,
        posthogPackages: [],
        guestPreview: false,
        nativeSQLite: false,
        markdown: false,
        drawing: false,
        simulators: false,
      }
reportIOSPhase('resolve app graph and native imports')
const swiftPackages = (
  iosShell?.iosAppSwiftPackages(nativeImports.swiftPackages, intentPackages) ??
  nativeImports.swiftPackages
).map((directory) => ({
  directory,
  ...writeSwiftPackageArtifacts(directory, 'ios'),
}))
// custom host code can use native groups outside the bundled module graph; app native
// modules that never reference One controls or groups keep the analyzed link set
const customHostUsesOneGroups = (manifestPath: string | undefined) => {
  if (!manifestPath) return false
  const sources: unknown = JSON.parse(readFileSync(manifestPath, 'utf8'))
  if (!Array.isArray(sources)) return true
  return sources.some(
    (source) =>
      typeof source === 'string' &&
      /\b(?:PeachOneControls|OneNative|ONE_GROUP_)\b/.test(readFileSync(source, 'utf8')),
  )
}
const linkSet = iosAppLinkSet(nativeImports, {
  plainIOS,
  compiled,
  customHost: Boolean(
    appMain ||
    customHostUsesOneGroups(process.env.PEACH_HOST_SWIFT_SOURCES) ||
    customHostUsesOneGroups(process.env.PEACH_HOST_OBJC_SOURCES),
  ),
  nativeExtensions: Boolean(
    !oneApp ||
    process.env.PEACH_HOST_SWIFT_SOURCES ||
    process.env.PEACH_HOST_OBJC_SOURCES ||
    widgetSources ||
    headless ||
    oneOptions?.nativeCompiler?.iosNitroModules?.length ||
    appPackages.swiftFlags.length ||
    appPackages.linkFlags.length ||
    swiftPackages.some(({ views }) => Object.keys(views).length),
  ),
  headlessServices: headless?.services,
})
const {
  groups: linkGroups,
  linksWeb,
  linksLanguageModel,
  linksWebGPU,
  linksPhysics,
  linksKtx2,
  linksGameAudio,
  linksVideo,
  linksMedia,
  linksRuntimeCss,
  linksDevMenu,
  deferSwiftUI,
} = linkSet
const nativeServices = react ? linkSet.services : []
const externalSkia = process.env.PEACH_CLOSURE_SKIA
const engineObject = join(engine, 'BunEngine.o')
const sdkSettings = ios ? join(sdkPath, 'SDKSettings.json') : ''
const hostScript = join(bundle, 'host.js')
const sdkSelection = nativeImports.oneSdkSelection
const simulatorEntitlements =
  !runtimeOut &&
  mode === 'ios-simulator' &&
  iosShell &&
  (nativeServices.length || iosAppGroups.length || iosShell.iosPushEnvironment(manifest))
    ? iosShell.simulatorEntitlementLinkFlags(
        output,
        manifest?.ios?.bundleId ?? 'dev.peach.react-host',
        iosAppGroups,
        iosShell.iosPushEnvironment(manifest),
      )
    : []
let startupOrder = join(here, 'ios/startup.order')
if (react && mode === 'ios-simulator') {
  const order =
    readFileSync(startupOrder, 'utf8') +
    readFileSync(join(here, 'ios/startup-simulator.order'), 'utf8')
  startupOrder = join(output, 'startup.order')
  writeFileSync(startupOrder, order)
}
function nativeLinkSources() {
  // the link cache tracks native codegen inputs. the link set below captures native demand from the app graph.
  return iosNativeSourceKey(
    repo,
    hostProjectRoot,
    [...oneServiceSpecFiles(), oneLinkSetFile].map((path) => relative(repo, path)),
  )
}
const cachedSources =
  ios &&
  compiled &&
  oneApp &&
  process.env.PEACH_HOST_PACKAGES &&
  !sanitize &&
  !externalSkia &&
  !process.env.PEACH_CLOSURE_LIBS &&
  !appMain &&
  !process.env.PEACH_HOST_SWIFT_SOURCES &&
  !process.env.PEACH_HOST_OBJC_SOURCES &&
  !headless &&
  !intentPackages &&
  !widgetSources
    ? nativeLinkSources()
    : undefined
const linkConfig = {
  sdkPath,
  iosDeploymentTarget,
  simulatorEntitlements: simulatorEntitlements.length
    ? [manifest?.ios?.bundleId, iosAppGroups, iosShell?.iosPushEnvironment(manifest)]
    : undefined,
  directHostDispatch,
  plainIOS,
  linkSet,
  sdkEntries:
    sdkSelection &&
    Array.from(sdkSelection.entries, ([name, entries]) => [
      name,
      [...entries].sort((a, b) => a - b),
    ]).sort(([a], [b]) => String(a).localeCompare(String(b))),
  sdkProtocols: sdkSelection && [...sdkSelection.protocols].sort(),
  sdkFrameworks: nativeImports.oneSdkFrameworks,
  guestPreview: nativeImports.guestPreview,
  nativeSQLite: nativeImports.nativeSQLite,
  nitroPackages: nativeImports.nitroPackages,
  nitroImage: nativeImports.nitroImage,
  nitroWebImage: nativeImports.nitroWebImage,
  posthogPackages: nativeImports.posthogPackages,
  drawing: nativeImports.drawing,
  markdown: nativeImports.markdown,
  swiftPackages: swiftPackages.map(({ directory, packageId, files, hash }) => [
    packageId,
    hash,
    Object.keys(files).map((name) => [
      name,
      createHash('sha256')
        .update(readFileSync(join(directory, name)))
        .digest('hex'),
    ]),
  ]),
  nitroModules: oneOptions?.nativeCompiler?.iosNitroModules,
  appPackages,
}
const linkFiles = [sdkSettings, bunCompiler, engineObject, ...appPackages.inputs]
const nativeCache = cachedSources
  ? iosNativeLinkCache(
      output,
      cachedSources,
      linkConfig,
      linkFiles,
      linksWebGPU ? [join(bundle, 'PeachMetalLibraries')] : [],
    )
  : undefined
const devHost =
  ios &&
  react &&
  devURL &&
  !inspect &&
  !sanitize &&
  !externalSkia &&
  !process.env.PEACH_CLOSURE_LIBS &&
  !appMain &&
  !process.env.PEACH_HOST_SWIFT_SOURCES &&
  !process.env.PEACH_HOST_OBJC_SOURCES &&
  !headless &&
  !intentPackages &&
  !widgetSources
    ? iosDevHostReceipt(
        output,
        bundle,
        {
          ...linkConfig,
          devURL: devURL.href,
          appShell: iosShell?.iosAppShellKey(manifest, hostProjectRoot),
        },
        linkFiles,
        () => iosNativeSourceKey(repo, hostProjectRoot),
      )
    : undefined
if (devHost?.current()) {
  console.log(`iOS ${sdk}: development host unchanged`)
  console.log(bundle)
  process.exit(0)
}
const cachedLink = nativeCache?.read()
reportIOSPhase('check native link receipt')
if (cachedLink) {
  console.log('Using cached iOS native link inputs')
  buildHostScript()
  await assembleCompiledIOS(cachedLink)
  console.log(bundle)
  process.exit(0)
}
if (compiled)
  console.log(
    `iOS ${sdk}: ${nativeCache ? 'native link inputs changed or missing' : 'native link receipt unavailable for this build'}; checking component caches before compiling`,
  )
// an interrupted native rebuild may have changed files from the previous receipt.
rmSync(join(output, 'native-link.json'), { force: true })

const nativeTree =
  wasm || externalSkia ? null : nativeSkiaTree(mode === 'native' ? 'host' : mode)
const skia = externalSkia ?? wasmTree?.skia ?? nativeTree!.skia
const libraries =
  process.env.PEACH_CLOSURE_LIBS ??
  (wasmTree ? wasmTree.libraries : nativeSkiaLibraries(mode === 'native' ? 'host' : mode))
let dawnInclude = join(libraries, 'gen/third_party/dawn/include')
if (
  nativeTree &&
  !process.env.PEACH_CLOSURE_LIBS &&
  !existsSync(join(libraries, 'source-key'))
) {
  if (syntaxOnly) {
    // generate the same headers as Dawn's CMake targets without joining a full archive build.
    prepareNativeSkiaSource(nativeTree)
    const externals = join(skia, 'third_party/externals')
    const dawn = join(externals, 'dawn')
    const dawnJsonPath = join(dawn, 'src/dawn/dawn.json')
    const dawnKey = createHash('sha256')
      .update(nativeTree.key)
      .update('\0')
      .update(readFileSync(dawnJsonPath))
      .digest('hex')
      .slice(0, 16)
    const cachedDawnRoot = join(
      sharedClosureCacheDir('peach-closure-dawn-headers'),
      dawnKey,
    )
    const cachedDawnInclude = join(cachedDawnRoot, 'include')
    if (
      existsSync(join(cachedDawnRoot, '.ready')) &&
      existsSync(join(cachedDawnInclude, 'dawn/webgpu.h'))
    ) {
      dawnInclude = cachedDawnInclude
    } else {
      run('python3', [
        join(dawn, 'generator/dawn_json_generator.py'),
        '--template-dir',
        join(dawn, 'generator/templates'),
        '--root-dir',
        dawn,
        '--output-dir',
        output,
        '--dawn-json',
        dawnJsonPath,
        '--targets',
        'headers,cpp_headers',
        '--jinja2-path',
        join(externals, 'jinja2'),
        '--markupsafe-path',
        join(externals, 'markupsafe'),
      ])
      dawnInclude = join(output, 'include')
      const stage = `${cachedDawnRoot}.${process.pid}.${Math.random().toString(36).slice(2)}`
      try {
        mkdirSync(dirname(cachedDawnRoot), { recursive: true })
        cpSync(dawnInclude, join(stage, 'include'), {
          recursive: true,
          mode: fsConstants.COPYFILE_FICLONE,
        })
        writeFileSync(join(stage, '.ready'), dawnKey)
        renameSync(stage, cachedDawnRoot)
      } catch {
        rmSync(stage, { recursive: true, force: true })
      }
    }
  } else run('bun', [join(here, 'prepare-native.ts'), mode === 'native' ? 'host' : mode])
}
const pathops = join(libraries, 'obj/src/pathops')
const pathopsObjects =
  light ||
  syntaxOnly ||
  (!wasm && !statSync(pathops, { throwIfNoEntry: false })?.isDirectory())
    ? []
    : readdirSync(pathops)
        .filter((name) => name.endsWith(windows ? '.obj' : '.o'))
        .map((name) => join(pathops, name))
if (!wasm) {
  const missing = (
    syntaxOnly
      ? [join(dawnInclude, 'dawn/webgpu.h')]
      : [
          join(libraries, windows ? 'skia.lib' : 'libskia.a'),
          join(libraries, windows ? 'skshaper.lib' : 'libskshaper.a'),
          join(libraries, windows ? 'dawn_combined.lib' : 'libdawn_combined.a'),
          join(dawnInclude, 'dawn/webgpu.h'),
        ]
  ).filter((file) => !statSync(file, { throwIfNoEntry: false })?.isFile())
  if (!syntaxOnly && !pathopsObjects.length)
    missing.push(join(pathops, windows ? '*.obj' : '*.o'))
  if (missing.length)
    throw new Error(
      `incomplete native Skia inputs in ${libraries}:\n  ${missing.join('\n  ')}`,
    )
}
const ndk = android ? androidClang(nativeSkiaAndroidNdk(libraries), mode) : undefined
copyFileSync(
  join(native, 'core/style/peach_core_closure_fields.h'),
  join(output, 'peach_core_closure_fields.h'),
)
writeFileSync(join(output, 'layout_keys.inc'), layoutKeysInclude())
if (!light) {
  if (nativeTree && (!syntaxOnly || !existsSync(join(skia, 'include'))))
    prepareNativeSkiaSource(nativeTree)
  if (!syntaxOnly)
    split(
      readFileSync(join(skia, 'third_party/externals/icu/flutter/icudtl.dat')),
      output,
    )
}

function run(command: string, args: string[], env = process.env) {
  const result = spawnSync(command, args, { stdio: 'inherit', env })
  if (result.error) throw result.error
  if (result.status !== 0) process.exit(result.status ?? 1)
}

function buildHostScript() {
  mkdirSync(bundle, { recursive: true })
  run(bunCompiler, [
    'build',
    join(dirname(here), 'ios/globals.ts'),
    '--format=iife',
    '--target=browser',
    ...(runtimeOut ? ['--minify'] : []),
    '--outfile=' + hostScript,
    '--metafile=' + join(output, 'host-metafile.json'),
  ])
}

function buildIOSArtwork(toolchainKey: string) {
  return iosShell!.buildIOSArtwork({
    app: manifest,
    root: hostProjectRoot,
    bundle,
    output,
    sdk,
    deploymentTarget: iosDeploymentTarget,
    toolchainKey,
  })
}

async function assembleCompiledIOS({
  inputs,
  resources,
  guestFramework,
  deferredFrameworks,
}: {
  inputs: string[]
  resources: string[]
  guestFramework?: string
  deferredFrameworks?: string[]
}) {
  if (!nativeImports.aot) throw new Error('the iOS app has no compiled graph')
  const { prepareIOSAppProgram, finishIOSApp } = await import('../ios/assemble')
  const binary = join(bundle, 'PeachCoreHost')
  const target = join(output, 'linked', 'PeachCoreHost')
  const bunProgram = prepareIOSAppProgram({
    sdk,
    engineObject,
    compiler: bunCompiler,
    output,
    aot: nativeImports.aot,
    define: {
      'process.env.PEACH_RUNTIME_CSS_COMPILER': JSON.stringify(
        linksRuntimeCss ? '1' : '0',
      ),
      'process.env.PEACH_DEV_MENU': JSON.stringify(linksDevMenu ? '1' : '0'),
    },
  })
  reportIOSPhase('compile app program')
  linkAppleProgram({
    sdk,
    sdkPath,
    deploymentTarget: iosDeploymentTarget,
    inputs,
    program: bunProgram.program,
    binary: target,
  })
  checkDeferredFrameworkBindings(target, deferredFrameworks ?? [])
  reportIOSPhase('link app executable')
  await finishIOSApp({
    artwork: await buildIOSArtwork(
      readFileSync(join(sdkPath, 'SDKSettings.json'), 'utf8'),
    ),
    bundle,
    binary,
    target,
    output,
    sdk,
    sdkPath,
    iosDeploymentTarget,
    manifest,
    oneApp,
    widgetSources,
    headless,
    devURL,
    react,
    compiled,
    bunProgram,
    hostProjectRoot,
    guestFramework,
    deferredFrameworks,
    resources,
    replaceResources: posthogResources,
    nativeAssets: nativeImports.nativeAssets,
    aot: nativeImports.aot,
    moduleContract: nativeImports.moduleContract,
    linksWebGPU,
  })
  reportIOSPhase('assemble app, symbols, and signature')
  console.log(
    `iOS ${sdk}: total ${((performance.now() - iosBuildStarted) / 1000).toFixed(2)}s`,
  )
}

const guestPreviewRoot = nativeImports.guestPreview
  ? nativePackageRoot(hostProjectRoot, 'peach-preview')
  : undefined
const guestFramework = guestPreviewRoot
  ? join(
      output,
      'guest-preview',
      'PeachNative.xcframework',
      mode === 'ios-simulator' ? 'ios-arm64-simulator' : 'ios-arm64',
      'PeachNative.framework',
    )
  : undefined
const guestPreviewLink = guestFramework
  ? ['-F' + dirname(guestFramework), '-framework', 'PeachNative']
  : []
const deferGuestPreview = guestFramework !== undefined && compiled && plainIOS
if (guestFramework) {
  const { R2_ACCESS_KEY: _uploadKey, ...environment } = process.env
  run(
    process.execPath,
    [
      '--no-env-file',
      join(repo, 'packages/peach-preview/framework/framework.ts'),
      '--ensure',
      join(output, 'guest-preview'),
      '--slice',
      mode,
    ],
    environment,
  )
}

const reanimatedSources = [
  'animation/reanimated_program.cpp',
  'animation/reanimated_store.cpp',
]
const sources = [
  'jobs.cpp',
  'scene-table.cpp',
  'layout/layout.cpp',
  'layout/block_layout.cpp',
  'layout/float_shape.cpp',
  'layout/grid_layout.cpp',
  'layout/grid_style.cpp',
  'layout/style_record.cpp',
  'layout/authored_layout.cpp',
  'animation/motion.cpp',
  ...(!wasm || webgpu ? ['animation/animation_clock.cpp', 'animation/spring.cpp'] : []),
  'animation/animation.cpp',
  'animation/live_style.cpp',
  ...(plainIOS ? [] : reanimatedSources),
  ...(!wasm
    ? [
        ...(directHostDispatch
          ? ['core/host_import_table.cpp']
          : ['core/host_import.cpp']),
        'core/host_now.cpp',
        'core/host_handle.cpp',
      ]
    : []),
  ...(wasm && standalonePaint ? ['core/host_now.cpp', 'core/host_handle.cpp'] : []),
  ...(!wasm || standalonePaint ? ['frame-breakdown.cpp'] : []),
  ...(light
    ? []
    : [
        'layout/inline_alignment.cpp',
        'layout/inline_layout.cpp',
        ...(coreTextInline ? ['text/core_text_inline.cpp'] : []),
        'layout/layout_frame.cpp',
        'core/leaf_record.cpp',
        'composite/compositor_recording.cpp',
        'image/image_cache_host.cpp',
        'composite/layer_hosts.cpp',
        'paint/box.cpp',
        'paint/walk.cpp',
        'paint/walk_backdrop_deps.cpp',
        'paint/walk_damage.cpp',
        'paint/walk_extents.cpp',
        'paint/walk_glass.cpp',
        'paint/walk_hosts.cpp',
        'paint/walk_image.cpp',
        'paint/walk_material.cpp',
        'paint/walk_retained.cpp',
        'paint/walk_scroll_table.cpp',
        'paint/walk_shadows_borders.cpp',
        'paint/walk_text.cpp',
        'paint/svg_paint.cpp',
        'image/image_cache.cpp',
        'image/symbol_metrics.cpp',
        'paint/image_paint.cpp',
        'paint/filter_ops.cpp',
        'paint/glass_author.cpp',
        'paint/glass_resolve.cpp',
        'paint/tenant_blur.cpp',
        'paint/android_stretch.cpp',
        'paint/backdrop_policy.cpp',
        'paint/numeric_text.cpp',
        'paint/portal_plan.cpp',
        'paint/scroll_chrome.cpp',
        'paint/scroll_refresh.cpp',
        'paint/text_decoration.cpp',
        'paint/text_draw.cpp',
        'paint/text_input.cpp',
        'paint/text_edit_menu.cpp',
        'paint/text_input_overlay.cpp',
        'paint/text_prepare.cpp',
        'paint/text_transport.cpp',
        'paint/one_layer_shader.cpp',
        'paint/webview_frame.cpp',
        'paint/wireframe.cpp',
        'text/attributed_paragraph_paint.cpp',
        'text/font_registry.cpp',
        'text/paragraph.cpp',
        'text/selection.cpp',
        ...(standalonePaint ? [] : ['peach/text/text_ellipsis.cpp']),
        'text/text_measurements.cpp',
        'text/text_transform.cpp',
        'text-data/icu-data.cpp',
        'paint/activity_indicator.cpp',
        'paint/glass_morph.cpp',
        ...(standalonePaint
          ? []
          : ['peach/frame/frame.cpp', 'peach/frame/frame_driver.cpp']),
        'frame/surface_render.cpp',
      ]),
]
if (!syntaxOnly) {
  const definitions: string[] = []
  const resolved = new Set<string>()
  for (const source of [...sources, 'paint/host_composite.h']) {
    for (const match of readFileSync(join(native, source), 'utf8').matchAll(
      /EM_JS\(\s*(\w+)\s*,\s*(\w+)\s*,\s*(\([^)]*\))/g,
    )) {
      const [, ret, name, params] = match
      if (!resolved.has(name))
        definitions.push(`extern "C" ${ret} ${name}${params} { unavailable("${name}"); }`)
    }
  }
  writeFileSync(
    join(output, 'imports.cpp'),
    `#include <cstdint>\n#include <cstdio>\n#include <cstdlib>\n[[noreturn]] static void unavailable(const char* name) { std::fprintf(stderr, "unexpected core import: %s\\n", name); std::abort(); }\n${definitions.join('\n')}\n`,
  )
}

// native builds record through graphite on dawn (core-abi/peach_core_gpu.h)
const webgpuIncludes = webgpu
  ? [join(dirname(port), 'webgpu/include'), join(dirname(port), 'webgpu_cpp/include')]
  : [join(skia, 'third_party/externals/dawn/include'), dawnInclude]
const gpuFlags = [
  '-DPEACH_CORE_GPU',
  '-DSK_GRAPHITE',
  '-DSK_DAWN',
  ...webgpuIncludes.map((path) => '-I' + path),
]
const [compiler, ...compilerArgs] =
  mode === 'native'
    ? ['clang++', ...(app === 'library' && process.platform === 'linux' ? ['-fPIC'] : [])]
    : ios
      ? [
          'xcrun',
          '--sdk',
          sdk,
          'clang++',
          '-target',
          `arm64-apple-ios${iosDeploymentTarget}${mode === 'ios' ? '' : '-simulator'}`,
        ]
      : ndk
        ? [ndk.cxx, ndk.target, '-fPIC']
        : [join(skia, 'third_party/externals/emsdk/upstream/emscripten/em++')]
const version = spawnSync(compiler, [...compilerArgs, '--version'], {
  encoding: 'utf8',
})
if (version.status !== 0) throw new Error(version.stderr || 'compiler unavailable')
// wasm and compiled iOS release optimize cold native code for size, promoting hot frame-path units to speed
const iosReleaseSize = ios && (compiled || Boolean(runtimeOut)) && !sanitize
const optimize = wasm || iosReleaseSize ? '-Oz' : sanitize ? '-O1' : '-O2'
const fuzzCoverage = sanitize === 'asan,ubsan' && process.env.PEACH_FUZZ_COVERAGE === '1'
const engineChecks = [
  ...cppChecks(Boolean(devURL) || Boolean(sanitize)),
  ...sanitizerCompileFlags(sanitize, { noRtti: true }),
  ...(sanitize === 'asan,ubsan' ? ['-DPEACH_SANITIZE_EXTERNAL_SKIA'] : []),
  ...(mode === 'native' && process.platform === 'linux' ? ['-D_GLIBCXX_ASSERTIONS'] : []),
]
const fuzzCoveragePrefixes = [
  join(dirname(here), 'core') + sep,
  join(dirname(here), 'list') + sep,
  join(dirname(here), 'style') + sep,
  join(dirname(here), 'value') + sep,
  join(dirname(here), 'mount') + sep,
  join(native, 'layout') + sep,
]
const fuzzCoverageFiles = new Set([
  join(native, 'scene-table.cpp'),
  join(native, 'text/text_record.cpp'),
  join(native, 'core/txn.cpp'),
  join(native, 'core/node_table.cpp'),
  join(native, 'core/node_author.cpp'),
  join(native, 'core/scene_import.cpp'),
  join(native, 'core/scene_publish.cpp'),
  join(native, 'core/leaf_record.cpp'),
])
const needsFuzzCoverage = (source: string) =>
  fuzzCoverage &&
  (fuzzCoverageFiles.has(source) ||
    fuzzCoveragePrefixes.some((prefix) => source.startsWith(prefix)))
const flags = [
  ...compilerArgs,
  '-std=c++20',
  optimize,
  ...(rasterAbi ? ['-flto'] : []),
  ...(compiled ? ['-gline-tables-only'] : []),
  '-DNDEBUG',
  ...(!windows
    ? [
        `-ffile-prefix-map=${repo}=/src/contrast`,
        `-ffile-prefix-map=${dirname(skia)}=/build/skia`,
        `-ffile-prefix-map=${homedir()}=/build`,
      ]
    : []),
  ...(windows
    ? [
        '-fms-runtime-lib=static',
        '-flto=thin',
        '-Wa,-mbig-obj',
        '-D_USE_MATH_DEFINES',
        '-DNOMINMAX',
        '-DWIN32_LEAN_AND_MEAN',
        '-D_HAS_EXCEPTIONS=0',
        '-DU_STATIC_IMPLEMENTATION',
      ]
    : []),
  ...(simulatorEngine
    ? [
        // inline exports stay in the library (emscripten/emscripten.h)
        '-DPEACH_KEEP_EXPORTS',
        // typescript reads and writes the pointer lanes (native/pointer_lane.h)
        '-DPEACH_NUMERIC_POINTER_LANES',
      ]
    : [
        '-DPEACH_CORE_ABI',
        ...(standalonePaint || (!wasm && !library) || typedHostLibrary
          ? ['-DPEACH_STANDALONE_CORE']
          : []),
        // no core abi call gives a node a swiftui kind; the engine sets them itself
        '-DPEACH_NO_SWIFT_LAYOUT',
        // core-abi builds omit the headless simulator's CPU glass raster evaluator
        '-DPEACH_NO_CPU_GLASS_RASTER',
        // the gesture kinds peach_recognizer_kind names (native/core/input/gesture_arena.h)
        '-DPEACH_GESTURE_KINDS=9',
        // no core abi call sets the trace mask (native/core/trace.h)
        '-DPEACH_CORE_TRACE=0',
      ]),
  // tiers 1 and 2 render the browser's text, so light lays out no inline boxes
  ...(light ? ['-DPEACH_NO_INLINE_LAYOUT', '-DPEACH_NO_CSS_CASCADE'] : []),
  ...(wasm && app !== 'abi' ? ['-DPEACH_STANDALONE_WASM_LISTS'] : []),
  '-fno-exceptions',
  '-fno-rtti',
  '-ffunction-sections',
  '-fdata-sections',
  ...(plainIOS ? ['-DPEACH_NO_REANIMATED'] : []),
  ...(directHostDispatch ? ['-DPEACH_HOST_DIRECT_DISPATCH', '-DPEACH_HOST_NO_JS'] : []),
  '-I' + here,
  '-I' + dirname(here),
  '-I' + output,
  '-I' + skia,
  ...(react ? ['-iquote', resolve(engine, '../..')] : []),
  '-I' + join(native, 'third_party/yoga'),
  '-I' + join(skia, 'third_party/externals/zlib'),
  // the font data and image decoders read freetype, harfbuzz and libjpeg directly
  '-I' + join(skia, 'third_party/externals/freetype/include'),
  '-I' + join(skia, 'third_party/freetype2/include/freetype-no-type1'),
  '-I' + join(skia, 'third_party/externals/harfbuzz/src'),
  '-I' + join(skia, 'third_party/externals/libjpeg-turbo/src'),
  ...(light
    ? []
    : [
        '-I' + join(skia, 'third_party/externals/icu/source/common'),
        '-DU_DISABLE_RENAMING=1',
        '-DPEACH_ICU_FULL_CONTROL=1',
      ]),
  '-DSK_UNICODE_AVAILABLE',
  '-DSK_UNICODE_ICU_IMPLEMENTATION',
  '-DSK_SHAPER_HARFBUZZ_AVAILABLE',
  '-DSK_SHAPER_UNICODE_AVAILABLE',
  '-DSK_SHAPER_PRIMITIVE_AVAILABLE',
  '-include',
  join(here, 'prelude.h'),
  ...(wasm ? ['-DSK_TRIVIAL_ABI=[[clang::trivial_abi]]'] : []),
  ...(!wasm || webgpu ? gpuFlags : []),
]
const objects: string[] = []
const nativeServiceLibraries: string[] = []
let runtimeSdkBindings: Awaited<ReturnType<typeof oneRuntimeSdkBindings>> | undefined
let runtimeServiceInputs: Readonly<Record<string, readonly string[]>> = {}
let runtimeGroupInputs: AppleRuntimeGroupInputs[] = []
let runtimeCompileKit: AppleCompileKit | undefined
const deferredNative: Array<() => ReturnType<typeof linkDeferredAppleFramework>> = []
const swiftPMFrameworks: string[] = []
const slots = nativeBuildJobs()
let held = 0
const queued: (() => void)[] = []
const children = new Set<ChildProcess>()
const compileQueue: Parameters<ReturnType<typeof createObjectCompiler>>[] = []
const isolatedQueue: Array<{
  executable: string
  source: string
  target: string
  sourceFlags: string[]
  extraFlags: string[]
}> = []
async function runSlot(command: string, args: string[], cwd?: string) {
  if (held < slots) held++
  else await new Promise<void>((start) => queued.push(start))
  await new Promise<void>((done) => {
    const child = execFile(
      command,
      args,
      { maxBuffer: 1 << 28, ...(cwd ? { cwd } : {}) },
      (error, stdout, stderr) => {
        children.delete(child)
        process.stdout.write(stdout)
        process.stderr.write(stderr)
        if (error) {
          for (const other of children) other.kill()
          process.exit(typeof error.code === 'number' ? error.code : 1)
        }
        done()
      },
    )
    children.add(child)
  })
  const next = queued.shift()
  if (next) next()
  else held--
}
// the react host's core objects come from the module store; compile records them until the core is requested
let core: { source: string; label: string; args: string[] }[] | null =
  react && !process.env.PEACH_CLOSURE_SKIA && !process.env.PEACH_CLOSURE_LIBS ? [] : null
const objectPortablePrefixes: Array<[string, string]> = []
if (skia) objectPortablePrefixes.push([skia, '<skia>'])
if (sdkPath) objectPortablePrefixes.push([sdkPath, '<sdk>'])
async function drainCompileQueue() {
  const compileObject = createObjectCompiler({
    output,
    repo,
    mode,
    compiler,
    version: version.stdout.split('\n')[0] ?? version.stdout,
    skia:
      nativeTree &&
      (react || (mode === 'native' && simulatorEngine && !process.env.PEACH_CLOSURE_LIBS))
        ? { source: skia, libraries }
        : undefined,
    portablePrefixes: objectPortablePrefixes,
    run: runSlot,
  })
  const host =
    (compiled || devURL) && plainIOS && !sanitize && nativeTree
      ? compileQueue.filter(([source]) => source.startsWith(dirname(here) + sep))
      : []
  let fleet
  if (nativeTree && host.length && host.every(([, object]) => !existsSync(object))) {
    const sources = host.map(([source, object]) => [
      basename(object),
      createHash('sha256').update(readFileSync(source)).digest('hex'),
    ])
    const key = createHash('sha256')
      .update(nativeTree.key)
      .update(readFileSync(sdkSettings))
      .update(JSON.stringify(linkSet))
      .update(JSON.stringify(sources))
      .digest('hex')
      .slice(0, 16)
    fleet = iosFleetObjects(output, 'host-' + mode + (devURL ? '-dev' : '-compiled'), key)
  }
  // a different pin can seed matching objects, never the link list. the compiler
  // checks each candidate against this tree's flags, source and headers below.
  const restored = await fleet?.restore()
  if (fleet && !restored) {
    using seed = mkdtempDisposableSync(join(output, '.host-'))
    if (await fleet.restoreSibling(seed.path)) {
      for (const [, object] of host) {
        const candidate = join(seed.path, basename(object))
        if (!existsSync(candidate)) continue
        for (const suffix of ['', '.d', '.inputs'])
          renameSync(candidate + suffix, object + suffix)
      }
    }
  }
  let next = 0
  let built = 0
  const isolatedCompilers = new Map<string, ReturnType<typeof createObjectCompiler>>()
  const isolatedVersion = JSON.stringify([
    version.stdout.split('\n')[0],
    wasmTree && basename(wasmTree.root),
    externalSkia,
    process.env.PEACH_CLOSURE_LIBS,
  ])
  const getIsolatedCompiler = (executable: string) => {
    let instance = isolatedCompilers.get(executable)
    if (!instance) {
      instance = createObjectCompiler({
        output,
        repo,
        mode: `${mode}-isolated`,
        compiler: executable,
        version: isolatedVersion,
        cwd: libraries,
        portablePrefixes: [[libraries, '<wasm-libs>'], ...objectPortablePrefixes],
        run: (command, args) => runSlot(command, args, libraries),
      })
      isolatedCompilers.set(executable, instance)
    }
    return instance
  }
  const totalTasks = compileQueue.length + isolatedQueue.length
  const worker = async () => {
    while (next < totalTasks) {
      const index = next++
      if (index < compileQueue.length) {
        if (await compileObject(...compileQueue[index]!)) built++
      } else {
        const entry = isolatedQueue[index - compileQueue.length]!
        const isolatedCompile = getIsolatedCompiler(entry.executable)
        if (
          await isolatedCompile(
            entry.source,
            entry.target,
            entry.sourceFlags,
            entry.extraFlags,
          )
        )
          built++
      }
    }
  }
  await Promise.all(Array.from({ length: Math.min(slots, totalTasks) }, () => worker()))
  if (host.length)
    console.log(`Compiled ${built} of ${compileQueue.length} native host objects`)
  if (!restored) await fleet?.publish(host.map(([, object]) => basename(object)))
}

const rasterHotSources = new Set([
  'core',
  'painter',
  'layout-layout.cpp',
  'paint-walk.cpp',
  'paint-walk_backdrop_deps.cpp',
  'paint-walk_damage.cpp',
  'paint-walk_extents.cpp',
  'paint-walk_glass.cpp',
  'paint-walk_hosts.cpp',
  'paint-walk_image.cpp',
  'paint-walk_material.cpp',
  'paint-walk_retained.cpp',
  'paint-walk_scroll_table.cpp',
  'paint-walk_shadows_borders.cpp',
  'paint-walk_text.cpp',
])
const iosHotSources = new Set([
  'core',
  'core-list',
  'native-values',
  'node-table',
  'scene-import',
  'scene-publish',
  'react-PeachMount',
  'react-PeachTableList',
  'react-PeachText',
  'react-PeachScroll',
  'react-PeachImage',
  'react-PeachDrawnRow',
  'react-PeachCommit',
  'react-PeachJSC',
  'react-PeachLayerStyle',
  'react-PeachReactViewController',
  'react-host-loop',
])
// a commit restyles and lays out inside one frame; -Oz doubles yoga's time and adds a third to the cascade's
const iosHotPrefixes = [
  'cascade-',
  'css-',
  'input-',
  'layout-',
  'mount-',
  'paint-style-',
  'text-',
  'yoga-',
]
const isIOSHotSource = (label: string) =>
  iosHotSources.has(label) || iosHotPrefixes.some((prefix) => label.startsWith(prefix))
const compiledSources = new Set<string>()
function compile(
  source: string,
  label: string,
  extra: string[] = [],
  base = flags,
  destination = objects,
) {
  compiledSources.add(source)
  if (rasterAbi && rasterHotSources.has(label)) extra = [...extra, '-O3']
  else if (iosReleaseSize && isIOSHotSource(label)) extra = [...extra, '-O2']
  const language = source.endsWith('.c')
    ? 'c'
    : source.endsWith('.m')
      ? 'objective-c'
      : null
  const languageFlags = (args: string[]) =>
    args.filter(
      (flag, index) =>
        !flag.startsWith('-std=') &&
        flag !== '-fno-rtti' &&
        flag !== '-frtti' &&
        !(flag === '-include' && args[index + 1] === join(here, 'prelude.h')) &&
        !(flag === join(here, 'prelude.h') && args[index - 1] === '-include'),
    )
  const ownCpp =
    !language &&
    ((source.startsWith(native + sep) &&
      !source.startsWith(join(native, 'third_party') + sep)) ||
      source.startsWith(dirname(here) + sep))
  const sourceFlags = language
    ? languageFlags(base)
    : [
        ...base,
        ...(ownCpp ? engineChecks : []),
        ...(ownCpp && needsFuzzCoverage(source) ? ['-fsanitize=fuzzer-no-link'] : []),
      ]
  const sourceExtra = language
    ? [...languageFlags(extra), '-x', language, '-std=gnu11']
    : [...extra]
  if (core) {
    core.push({ source, label, args: [...sourceFlags, ...sourceExtra] })
    return
  }
  const object = join(output, label + '.o')
  destination.push(object)
  compileQueue.push([source, object, sourceFlags, sourceExtra])
}
function yogaFiles(directory: string): string[] {
  return readdirSync(directory, { withFileTypes: true }).flatMap((entry) => {
    const path = join(directory, entry.name)
    return entry.isDirectory()
      ? yogaFiles(path)
      : entry.name.endsWith('.cpp')
        ? [path]
        : []
  })
}
if (syntaxOnly) {
  const allSimulatorSources = [
    ...engineSources(native),
    ...peachSimulatorSources(native),
    'peach/core/markdown/one_markdown.cpp',
  ]
  const unitKinds = new Map<string, 'engine' | 'rive' | 'usd' | 'pdf' | 'yoga'>()
  for (const source of allSimulatorSources) {
    if (!coreTextInline && source === 'text/core_text_inline.cpp') continue
    const kind = riveClientSources.has(source)
      ? 'rive'
      : usdClientSources.has(source)
        ? 'usd'
        : 'engine'
    unitKinds.set(join(native, source), kind)
  }
  const yogaIncludeRoot = join(native, 'third_party/yoga')
  const yogaSourceRoot = join(yogaIncludeRoot, 'yoga')
  for (const source of yogaFiles(yogaSourceRoot)) unitKinds.set(source, 'yoga')
  for (const source of pdfHostSources) unitKinds.set(join(native, source), 'pdf')
  unitKinds.set(join(dirname(here), 'core/calls.cpp'), 'engine')
  unitKinds.set(join(dirname(here), 'peach/core/scene_calls.cpp'), 'engine')

  const coreAbiRoot = dirname(here)
  const graphFiles: string[] = []
  const walkCpp = (directory: string) => {
    for (const entry of readdirSync(directory, { withFileTypes: true })) {
      if (entry.name === 'third_party' || entry.name === '.git') continue
      const full = join(directory, entry.name)
      if (entry.isDirectory()) walkCpp(full)
      else if (isNativeHeader(entry.name) || /\.(?:c|cc|cpp)$/.test(entry.name))
        graphFiles.push(full)
    }
  }
  walkCpp(native)
  walkCpp(yogaSourceRoot)
  walkCpp(coreAbiRoot)

  let selected: string[]
  if (syntaxChanged.length === 0) {
    selected = [...unitKinds.keys()].sort()
  } else {
    const knownFiles = new Set([
      ...graphFiles,
      ...syntaxChanged.map((rawPath) => resolve(repo, rawPath)),
    ])
    const includedBy = new Map<string, Set<string>>()
    const includeRoots = [native, coreAbiRoot, here, yogaIncludeRoot]
    for (const file of graphFiles) {
      const parentDir = dirname(file)
      const content = readFileSync(file, 'utf8')
      for (const match of content.matchAll(
        /^\s*#\s*include\s*(?:"([^"]+)"|<(yoga\/[^>]+)>)/gm,
      )) {
        const spec = match[1] ?? match[2]!
        const candidates = match[2]
          ? [resolve(yogaIncludeRoot, spec)]
          : [
              resolve(parentDir, spec),
              ...includeRoots.map((root) => resolve(root, spec)),
              ...(spec.startsWith('modules/canvaskit/peach/')
                ? [resolve(native, spec.slice('modules/canvaskit/peach/'.length))]
                : []),
            ]
        for (const candidate of candidates) {
          if (!knownFiles.has(candidate)) continue
          let consumers = includedBy.get(candidate)
          if (!consumers) {
            consumers = new Set()
            includedBy.set(candidate, consumers)
          }
          consumers.add(file)
          break
        }
      }
    }
    const visited = new Set<string>()
    const bfs: string[] = []
    for (const rawPath of syntaxChanged) {
      const full = resolve(repo, rawPath)
      if (!knownFiles.has(full) || visited.has(full)) continue
      visited.add(full)
      bfs.push(full)
    }
    for (let cursor = 0; cursor < bfs.length; ++cursor) {
      const consumers = includedBy.get(bfs[cursor]!)
      if (!consumers) continue
      for (const consumer of consumers) {
        if (visited.has(consumer)) continue
        visited.add(consumer)
        bfs.push(consumer)
      }
    }
    // LightUSD includes our overrides through the pinned checkout outside this graph.
    const overrides = usdHeaders().root + sep
    if (syntaxChanged.some((file) => resolve(repo, file).startsWith(overrides))) {
      for (const [file, kind] of unitKinds) if (kind === 'usd') visited.add(file)
    }
    selected = [...visited].filter((file) => unitKinds.has(file)).sort()
  }

  if (selected.includes(join(native, 'text-data/icu-data.cpp')))
    split(
      readFileSync(join(skia, 'third_party/externals/icu/flutter/icudtl.dat')),
      output,
    )

  let riveClientFlags: string[] | null = null
  let usdClientFlags: string[] | null = null
  let pdfClientFlags: string[] | null = null
  const stripForC = (args: string[]) =>
    args.filter(
      (flag, index) =>
        !flag.startsWith('-std=') &&
        flag !== '-fno-rtti' &&
        flag !== '-frtti' &&
        !(flag === '-include' && args[index + 1] === join(here, 'prelude.h')) &&
        !(flag === join(here, 'prelude.h') && args[index - 1] === '-include'),
    )
  const syntaxUnits: Array<{ source: string; args: string[] }> = selected.map((file) => {
    const kind = unitKinds.get(file)!
    const baseFlags =
      kind === 'rive'
        ? [...(riveClientFlags ??= upstreamClientFlags('rive', 'rive')), ...flags]
        : kind === 'usd'
          ? [...(usdClientFlags ??= upstreamClientFlags('usd', 'lightusd-cxx')), ...flags]
          : kind === 'pdf'
            ? (pdfClientFlags ??= pdfHostFlags(native))
            : flags
    const checks = kind === 'yoga' ? [] : engineChecks
    return {
      source: file,
      args: file.endsWith('.c')
        ? [...stripForC(baseFlags), '-x', 'c', '-std=gnu11', '-fsyntax-only']
        : [...baseFlags, ...checks, '-fsyntax-only'],
    }
  })
  // the core abi builds compile these files without the swift tree
  for (const file of selected)
    if (
      /\.cpp$/.test(file) &&
      readFileSync(file, 'utf8').includes('PEACH_NO_SWIFT_LAYOUT')
    )
      syntaxUnits.push({
        source: file,
        args: [
          ...flags,
          ...engineChecks,
          '-DPEACH_CORE_ABI',
          '-DPEACH_NO_SWIFT_LAYOUT',
          '-fsyntax-only',
        ],
      })
  // swift apps compile these files into their own engine
  // they import nothing from the host, and only the presence of the hyphenation matters here
  for (const header of ['peach_guest_host_imports.h', 'english_hyphenation.inc'])
    writeFileSync(join(output, header), '')
  for (const file of selected)
    if (
      unitKinds.get(file) === 'engine' &&
      file.startsWith(native + sep) &&
      isGuestEngineSource(relative(native, file), native)
    )
      syntaxUnits.push({
        source: file,
        args: [
          ...flags,
          ...engineChecks,
          '-DPEACH_GUEST',
          // this host's compiler has no wasm memory builtins
          '-D__builtin_wasm_memory_size(memory)=0',
          '-D__builtin_wasm_memory_grow(memory, pages)=0',
          '-D__builtin_wasm_memory_atomic_wait32(address, expected, timeout)=0',
          '-D__builtin_wasm_memory_atomic_notify(address, count)=0',
          '-fsyntax-only',
        ],
      })
  const repoHeaderLayout = graphFiles
    .filter(isNativeHeader)
    .map((file) => relative(repo, file))
    .sort()
  const layoutDigest = createHash('sha256')
    .update(nativeTree?.key ?? '')
    .update('\0')
    .update(nativeSkiaLayoutKey({ source: skia }))
    .update('\0')
    .update(repoHeaderLayout.join('\0'))
    .digest('hex')
  const checkSyntax = createSyntaxChecker({
    output,
    repo,
    compiler,
    version: version.stdout,
    mode: `${mode}:${app}`,
    layoutDigest,
    portablePrefixes: [[dawnInclude, '<dawn-headers>'], ...objectPortablePrefixes],
    run: runSlot,
  })
  const undefinedWeak = undefinedWeakSymbols([
    ...unitKinds.keys(),
    ...graphFiles.filter(isNativeHeader),
  ])
  if (undefinedWeak.length)
    throw new Error(
      `the desktop engine has no definition of ${undefinedWeak.join(', ')}. add a weak default beside the others in native/peach/composite/graphite_backend.cpp or native/peach/frame/frame.cpp`,
    )
  let syntaxNext = 0
  let syntaxCompiled = 0
  const syntaxWorker = async () => {
    while (syntaxNext < syntaxUnits.length) {
      const index = syntaxNext++
      const unit = syntaxUnits[index]!
      if (await checkSyntax(unit.source, unit.args, join(output, `syntax-${index}.d`)))
        syntaxCompiled++
    }
  }
  await Promise.all(
    Array.from({ length: Math.min(slots, syntaxUnits.length) }, () => syntaxWorker()),
  )
  console.log(
    `native simulator --syntax-only: checked ${selected.length}/${unitKinds.size} units (${syntaxCompiled} compiled, ${syntaxUnits.length - syntaxCompiled} cached) in ${((performance.now() - syntaxStarted) / 1000).toFixed(2)}s`,
  )
  process.exit(0)
}
if (!simulatorEngine) {
  for (const source of sources) {
    const standalone =
      standalonePaint &&
      [
        'paint/walk.cpp',
        'paint/walk_backdrop_deps.cpp',
        'paint/walk_damage.cpp',
        'paint/walk_extents.cpp',
        'paint/walk_glass.cpp',
        'paint/walk_hosts.cpp',
        'paint/walk_image.cpp',
        'paint/walk_material.cpp',
        'paint/walk_retained.cpp',
        'paint/walk_scroll_table.cpp',
        'paint/walk_shadows_borders.cpp',
        'paint/walk_text.cpp',
        'paint/text_input.cpp',
        'paint/text_input_overlay.cpp',
        'frame/surface_render.cpp',
        'frame-breakdown.cpp',
        'scene-table.cpp',
        'core/host_now.cpp',
      ].includes(source)
    compile(join(native, source), source.replaceAll('/', '-'), [
      ...(standalone ? ['-DPEACH_STANDALONE_PAINT'] : []),
      ...(stage &&
      (source === 'paint/walk.cpp' ||
        source === 'paint/walk_text.cpp' ||
        source === 'frame/surface_render.cpp')
        ? ['-DPEACH_STAGE_CORE']
        : []),
    ])
  }
}
compile(
  join(repo, 'packages/peach-engine/core-abi/build/emscripten-shim/motion-math.cpp'),
  'math',
)
if (!light) compile(join(here, 'emscripten/runtime.cpp'), 'emscripten-runtime')
if (!wasm) {
  compile(join(dirname(here), 'core/calls.cpp'), 'core-calls')
  if (simulatorEngine)
    compile(join(dirname(here), 'peach/core/scene_calls.cpp'), 'scene-calls')
}
if (!simulatorEngine) {
  if (webgpu)
    compile(
      join(native, 'peach/animation/kernel_worklet.cpp'),
      'kernel-worklet',
      [],
      flags.filter((flag) => flag !== '-I' + here),
    )
  compile(join(output, 'imports.cpp'), 'imports')
  compile(join(dirname(here), 'core/core.cpp'), 'core')
  if (!wasm) {
    compile(join(dirname(here), 'world/world.cpp'), 'world')
    for (const source of [
      'cull',
      'batches',
      'uploads',
      'frame_core',
      'animation',
      'renderer',
      'interaction',
    ])
      compile(join(dirname(here), `world/${source}.cpp`), 'world-' + source)
  }
  compile(join(dirname(here), 'core/dom-text.cpp'), 'dom-text')
  compile(join(dirname(here), 'core/dom-route.cpp'), 'dom-route')
  compile(join(dirname(here), 'mount/stream.cpp'), 'mount-stream')
  compile(join(dirname(here), 'mount/read.cpp'), 'mount-read')
  compile(join(native, 'core/resources.cpp'), 'resources')
  compile(
    join(native, 'core/accessibility/accessibility_record.cpp'),
    'accessibility-record',
  )
  compile(join(dirname(here), 'accessibility/accessibility.cpp'), 'accessibility')
  if (wasm && (rasterAbi || webgpu || light))
    compile(join(dirname(here), 'web/services.cpp'), 'web-services')
  if (wasm && (rasterAbi || webgpu))
    compile(join(dirname(here), 'web/pack_ops.cpp'), 'web-pack-ops')
  if (light) {
    compile(join(dirname(here), 'light/presenter.cpp'), 'light-presenter')
    for (const source of ['box_shadow', 'color_parse'])
      compile(join(native, 'core/style', source + '.cpp'), 'paint-style-' + source)
  } else {
    compile(join(here, 'painter.cpp'), 'painter', [
      ...(wptTextHinting ? ['-DPEACH_WPT_TEXT_HINTING'] : []),
      ...(stage ? ['-DPEACH_STAGE_CORE'] : []),
    ])
    if (android) compile(join(here, 'android-fonts.cpp'), 'android-fonts')
    compile(join(native, 'core/scene_bookkeeping.cpp'), 'scene-bookkeeping')
    compile(join(native, 'paint/svg_text.cpp'), 'svg-text')
    compile(join(native, 'core/vector/picture.cpp'), 'vector-skia')
    compile(join(native, 'text/font_catalog.cpp'), 'text-font-catalog')
    compile(join(native, 'text/font_policy.cpp'), 'text-font-policy')
    compile(join(native, 'text/attributed_paragraph.cpp'), 'attributed-paragraph')
    compile(join(native, 'text/paragraph_dimensions.cpp'), 'paragraph-dimensions')
    compile(join(native, 'core/paragraph_program.cpp'), 'paragraph-program')
  }
  compile(join(native, 'text/text_record.cpp'), 'text-record')
  compile(join(native, 'core/node_table.cpp'), 'node-table')
  compile(join(native, 'core/node_author.cpp'), 'node-author')
  compile(join(native, 'core/scene_import.cpp'), 'scene-import')
  compile(join(native, 'core/scene_publish.cpp'), 'scene-publish')
  compile(join(native, 'core/txn.cpp'), 'txn')
  compile(join(native, 'core/list/list.cpp'), 'core-list')
  compile(join(native, 'core/vector/vector.cpp'), 'vector-wire')
  compile(join(native, 'core/dom/selection.cpp'), 'dom-selection')
  compile(join(native, 'core/dom/geometry.cpp'), 'dom-geometry')
  compile(join(native, 'core/dom/accessibility.cpp'), 'dom-accessibility')
  compile(join(native, 'core/dom/focus.cpp'), 'dom-focus')
  compile(join(native, 'core/dom/route.cpp'), 'dom-route-walk')
  if (!light) {
    compile(join(native, 'core/dom/element_state.cpp'), 'dom-element-state')
    compile(
      join(native, 'core/dom/element_accessibility.cpp'),
      'dom-element-accessibility',
    )
  }
  compile(join(native, 'core/value/values.cpp'), 'native-values')
  // browser input adapters and the parity harness build with the shell
  for (const directory of [
    join(dirname(here), 'value'),
    join(dirname(here), 'style'),
    ...(light
      ? []
      : [
          join(native, 'core/style'),
          join(native, 'core/style/cascade'),
          join(native, 'core/css'),
        ]),
    join(dirname(here), 'keyboard'),
    // light's presenter owns the text seams: the browser shapes tier 2's text
    ...(light ? [] : [join(dirname(here), 'text')]),
    join(native, 'core/input'),
    ...(wasm ? [] : [join(native, 'core/services')]),
    join(dirname(here), 'input'),
    join(dirname(here), 'paint'),
    join(dirname(here), 'vector'),
  ])
    for (const name of readdirSync(directory).sort())
      if (
        name.endsWith('.cpp') &&
        !/(_wasm|parity|^(text_input_runtime|aux_pointer|touch_state|gesture_seam_host|page_input|shell_scroll|shell_scroll_registry|app_worker_input|helper_memory))\.cpp$/.test(
          name,
        )
      )
        compile(
          join(directory, name),
          (directory === join(native, 'core/style')
            ? 'paint-style'
            : basename(directory)) +
            '-' +
            name.slice(0, -4),
        )
  if (wasm)
    compile(join(native, 'core/services/service_value.cpp'), 'services-service_value')
  if (!light)
    compile(
      join(here, 'host.cpp'),
      'host',
      !wasm && !library ? ['-DPEACH_CLOSURE_LOCAL_HOST'] : [],
    )
  if (webgpu) {
    compile(join(native, 'peach/core/value_codec.cpp'), 'value-codec')
    compile(join(dirname(here), 'gpu/gpu_surface.cpp'), 'gpu-surface')
    compile(join(dirname(here), 'gpu/web/direct_webgpu.cpp'), 'direct-webgpu', [
      '-mreference-types',
    ])
    compile(join(dirname(here), 'gpu/web/bridge.cpp'), 'web-gpu-bridge', [
      '-mreference-types',
    ])
    compile(join(native, 'peach/composite/browser_tree.cpp'), 'composite-browser-tree')
    compile(join(native, 'composite/glass_program.cpp'), 'composite-glass-program')
  }
  if (!wasm) {
    compile(join(dirname(here), 'gpu/gpu_surface.cpp'), 'gpu-surface')
    compile(join(dirname(here), 'gpu/proof.cpp'), 'gpu-proof')
    compile(join(native, 'composite/glass_program.cpp'), 'composite-glass-program')
  }
}
for (const source of yogaFiles(join(native, 'third_party/yoga/yoga'))) {
  compile(source, 'yoga-' + source.slice(native.length).replaceAll(sep, '-'))
}
for (const name of light ? [] : readdirSync(join(skia, 'modules/skparagraph/src'))) {
  if (name.endsWith('.cpp'))
    compile(join(skia, 'modules/skparagraph/src', name), 'paragraph-' + name)
}
const engineLabels = new Set<string>()
const riveLabels = new Set<string>()
const pdfObjects: string[] = []
const linksEngineSources =
  !wasm && !react && !standaloneAndroid && !typedHostLibrary && !windows && !nativeAbi
if (linksEngineSources) {
  const allEngineSources = simulatorEngine
    ? [...engineSources(native), ...peachSimulatorSources(native)]
    : engineSources(native)
  // the simulator's rive host builds against the pinned rive-runtime; its own
  // include roots go first so its harfbuzz and yoga forks win over skia's and ours
  const rive = simulatorEngine ? upstreamUnits('rive') : []
  const riveClient = rive.length ? upstreamClientFlags('rive', 'rive') : []
  for (const unit of rive) {
    const label = `rive-${unit.library}-${unit.label}`
    riveLabels.add(label)
    compile(unit.source, label, ['-w'], [...unit.flags, ...flags])
  }
  const usd = simulatorEngine ? upstreamUnits('usd') : []
  const usdClient = usd.length ? upstreamClientFlags('usd', 'lightusd-cxx') : []
  for (const unit of usd)
    compile(
      unit.source,
      `usd-${unit.library}-${unit.label}`,
      ['-w'],
      [...unit.flags, ...flags],
    )
  // the Duo Swift guest host reads documents through native PDFium (./pdfium.ts)
  if (simulatorEngine)
    for (const source of pdfHostSources)
      compile(
        join(native, source),
        'engine-' + source.replaceAll('/', '-'),
        [],
        pdfHostFlags(native),
        pdfObjects,
      )
  for (const source of allEngineSources) {
    const path = join(native, source)
    if (
      compiledSources.has(path) ||
      (plainIOS && /^(peach\/)?animation\/reanimated_/.test(source)) ||
      (!coreTextInline && source === 'text/core_text_inline.cpp')
    )
      continue
    const label = 'engine-' + source.replaceAll('/', '-')
    if (riveClientSources.has(source)) {
      riveLabels.add(label)
      compile(path, label, [], [...riveClient, ...flags])
    } else if (usdClientSources.has(source))
      compile(path, label, [], [...usdClient, ...flags])
    else compile(path, label)
    engineLabels.add(label)
  }
  const markdownController = 'engine-core-markdown-one_markdown.cpp'
  compile(join(native, 'peach/core/markdown/one_markdown.cpp'), markdownController)
  engineLabels.add(markdownController)
}
let archivedCoreObjects: string[] = []
if (core) {
  const started = performance.now()
  const requests = core
  core = null
  const coreTarget = [
    mode,
    plainIOS ? 'plain' : '',
    compiled ? 'compiled' : devURL ? 'dev' : 'runtime',
    sanitize ? sanitize.replaceAll(',', '-') : '',
  ]
    .filter(Boolean)
    .join('-')
  const compilerVersion = version.stdout.split('\n')[0] ?? version.stdout
  const stored = await coreModule({
    repo,
    output,
    target: coreTarget,
    generated: [
      'imports.cpp',
      'peach_core_closure_fields.h',
      'layout_keys.inc',
      'icu-dictionary-package.h',
    ],
    compiler,
    identity: [
      compilerVersion,
      nativeTree?.key ?? '',
      readFileSync(join(sdkPath, 'SDKSettings.json'), 'utf8'),
    ],
    skia: nativeTree ? { source: skia, libraries } : undefined,
    builderHome,
    sdkPath,
    requests,
    run: runSlot,
  })
  if (react) archivedCoreObjects = stored.objects
  else objects.push(...stored.objects)
  reportIOSPhase('prepare native core', started)
}
const nativeArchiver = ndk?.ar ?? (process.platform === 'darwin' ? 'libtool' : 'ar')
const drawingStarted = performance.now()
const markdownLibraries: string[] = []
if (linksEngineSources || nativeImports.markdown || runtimeOut) {
  const markdown = join(output, 'markdown')
  run('bun', [join(dirname(here), 'markdown/build.ts'), mode, markdown])
  markdownLibraries.push(join(markdown, 'libpeachmarkdown.a'))
}
const drawingLibraries =
  light || windows
    ? []
    : await skiaDrawingModules(
        realpathSync(skia),
        wasm
          ? readFileSync(join(libraries, 'args.gn'), 'utf8')
          : nativeSkiaArguments(mode === 'native' ? 'host' : mode, []),
        wasm ? undefined : join(here, 'emscripten'),
        sdkPath,
        version.stdout.split('\n')[0] ?? version.stdout,
        slots,
        wasm ? join(dirname(compiler), 'emar') : nativeArchiver,
        wasm,
        standaloneAndroid ? 'svg' : 'all',
      )
reportIOSPhase('prepare drawing libraries', drawingStarted)
let nativeHostStarted = performance.now()
if (react) {
  const hostSwift: string[] = []
  if (process.env.PEACH_HOST_SWIFT_SOURCES) {
    const sources: unknown = JSON.parse(
      readFileSync(process.env.PEACH_HOST_SWIFT_SOURCES, 'utf8'),
    )
    if (
      !Array.isArray(sources) ||
      !sources.every(
        (source): source is string =>
          typeof source === 'string' && source.endsWith('.swift'),
      )
    )
      throw new Error(
        'PEACH_HOST_SWIFT_SOURCES must name a JSON array of Swift source paths',
      )
    hostSwift.push(...sources)
  }
  const toolchain = {
    sdk,
    sdkPath,
    target: `arm64-apple-ios${iosDeploymentTarget}${mode === 'ios' ? '' : '-simulator'}`,
    deploymentTarget: iosDeploymentTarget,
    optimizeSwift: !devURL,
    debugLines: compiled,
    run: runSlot,
  }
  const servicesStarted = performance.now()
  const sharedPartitionedServices = Boolean(runtimeOut)
  const services = await oneServicesModule(
    {
      ...toolchain,
      compiler: [compiler, ...compilerArgs],
      version: version.stdout.split('\n')[0] ?? version.stdout,
    },
    slots,
    plainIOS ? repo : hostProjectRoot,
    sharedPartitionedServices
      ? oneServices()
          .map(({ name }) => name)
          .sort()
      : nativeServices,
    sharedPartitionedServices ? undefined : linkGroups,
    !plainIOS,
    sharedPartitionedServices || linkSet.deferAppleSignIn,
    sharedPartitionedServices ? false : linkSet.deferPhotoServices,
    sharedPartitionedServices,
    deferSwiftUI,
  )
  const swiftUIInputs = services.deferredSwiftUIObjects
  if (deferSwiftUI)
    deferredNative.push(() =>
      linkDeferredAppleFramework(toolchain, output, 'OneSwiftUI', [
        ...swiftUIInputs,
        '-framework',
        'SwiftUI',
        '-Wl,-S,-x',
      ]),
    )
  objectPortablePrefixes.push(
    [services.directory, '<services>'],
    [hostProjectRoot, '<app>'],
    [resolve(engine, '../..'), '<bun-engine>'],
    ...nativeSkiaInputPrefixes({ source: skia, libraries }),
    [homedir(), '<home>'],
  )
  runtimeServiceInputs = services.serviceLinkInputs
  runtimeGroupInputs = services.groupLinkInputs
  for (const [library, linked] of [
    [physics, linksPhysics],
    [ktx2, linksKtx2],
  ] as const) {
    if (!runtimeOut && !linked) continue
    const { name, framework } = library
    const inputs = await iosGameLibrary(library, sdk, sdkPath, iosDeploymentTarget)
    if (runtimeOut) {
      runtimeGroupInputs.push({
        requires: [name],
        framework,
        inputs,
        otherwise: [],
      })
    } else {
      deferredNative.push(() =>
        linkDeferredAppleFramework(toolchain, output, framework, inputs),
      )
    }
  }
  if (runtimeOut) runtimeCompileKit = services
  objects.push(...services.objects)
  if (sharedPartitionedServices && !runtimeOut) {
    const activeGroups = linkGroups ?? Object.keys(oneLinkGroupCatalog.groups)
    const activeLinkSet = new Set([
      ...activeGroups,
      ...nativeServices,
      ...(nativeImports.markdown ? ['markdown'] : []),
      ...(nativeImports.drawing ? ['drawing'] : []),
      ...(linksWebGPU ? ['webgpu'] : []),
    ])
    if (linkSet.deferPhotoServices) {
      activeLinkSet.delete('photos')
      activeLinkSet.add('deferredPhotos')
    }
    for (const name of nativeServices) {
      const inputs = services.serviceLinkInputs[name]
      if (inputs) nativeServiceLibraries.push(...inputs)
    }
    const deferredPartitionInputs = new Map<string, string[]>()
    for (const part of services.groupLinkInputs) {
      if (
        !part.requires.every((name) => activeLinkSet.has(name)) ||
        part.excludes?.some((name) => activeLinkSet.has(name))
      ) {
        nativeServiceLibraries.push(...part.otherwise)
        continue
      }
      if (part.framework) {
        const list = deferredPartitionInputs.get(part.framework)
        if (list) list.push(...part.inputs)
        else deferredPartitionInputs.set(part.framework, [...part.inputs])
      } else {
        nativeServiceLibraries.push(...part.inputs)
      }
    }
    for (const [name, inputs] of deferredPartitionInputs)
      deferredNative.push(() =>
        linkDeferredAppleFramework(toolchain, output, name, [...new Set(inputs)]),
      )
  } else {
    for (const [name, inputs] of Object.entries(services.deferredFrameworks)) {
      if (!inputs.length) continue
      deferredNative.push(() =>
        linkDeferredAppleFramework(toolchain, output, name, inputs),
      )
    }
  }
  const serviceCompileFlags =
    sharedPartitionedServices && !runtimeOut
      ? (() => {
          const activeGroups = (linkGroups ?? Object.keys(oneLinkGroupCatalog.groups))
            .filter((group) => !(linkSet.deferPhotoServices && group === 'photos'))
            .map((group) => '-DONE_GROUP_' + group.toUpperCase())
          const filtered: string[] = []
          for (let i = 0; i < services.flags.length; i++) {
            const flag = services.flags[i]!
            if (flag.startsWith('-DONE_GROUP_')) continue
            if (flag === '-D' && services.flags[i + 1]?.startsWith('ONE_GROUP_')) {
              i++
              continue
            }
            filtered.push(flag)
          }
          return [...filtered, ...activeGroups]
        })()
      : services.flags
  reportIOSPhase('prepare One services and Swift controls', servicesStarted)
  const bindingsStarted = performance.now()
  if (runtimeOut) {
    runtimeSdkBindings = await oneRuntimeSdkBindings(
      toolchain,
      slots,
      nativeImports.oneSdkFrameworks,
      output,
    )
  } else {
    const sdkBindings = await oneIosSdkBindings(
      toolchain,
      slots,
      nativeImports.oneSdkFrameworks,
      linkGroups ? nativeImports.oneSdkSelection : undefined,
    )
    for (const files of sdkBindings.values()) objects.push(...files)
  }
  reportIOSPhase('prepare Swift SDK bindings', bindingsStarted)
  nativeHostStarted = performance.now()
  // base flags search the output first, where an older build left these
  for (const header of [
    'One-Swift.h',
    'PeachSwiftIncludes.h',
    'PeachOneControls-Swift.h',
    'NitroModules-Swift.h',
  ])
    rmSync(join(output, header), { force: true })
  const one = join(services.directory, 'node_modules/one/ios')
  const nitroOptions = appleNitroModules(
    hostProjectRoot,
    oneOptions?.nativeCompiler,
    nativeImports.nitroPackages,
  )
  const posthog =
    nativeImports.posthogPackages.length ||
    [...nitroOptions.values()].some(({ swiftPackage }) => swiftPackage === 'posthog-ios')
      ? await posthogIOSModule({ ...toolchain, jobs: slots })
      : undefined
  if (posthog) {
    objects.push(...posthog.objects)
    appPackages.resources.push(...posthog.resources)
    for (const { name, module } of nativeImports.posthogPackages) {
      const source = join(nativePackageRoot(hostProjectRoot, name), 'ios')
      const header = join(source, module + '-Bridging-Header.h')
      objects.push(
        await swiftModule(
          toolchain,
          output,
          module,
          [join(source, module + '.swift')],
          [...services.swiftFlags, ...posthog.swiftFlags, '-import-objc-header', header],
          [...services.headers, ...posthog.headers, header],
        ),
      )
      compile(join(source, module + '.mm'), module + '-bridge', [
        '-fobjc-arc',
        ...services.flags,
      ])
    }
    nativeServiceLibraries.push('-lz')
  }
  const nitroRoots = new Set(nitroOptions.keys())
  if (nativeImports.nitroImage || nativeImports.nitroWebImage)
    nitroRoots.add(nativePackageRoot(hostProjectRoot, 'react-native-nitro-image'))
  const webImageRoot = nativeImports.nitroWebImage
    ? nativePackageRoot(hostProjectRoot, 'react-native-nitro-web-image')
    : undefined
  const webImage = webImageRoot ? await sdWebImageInputs(output) : undefined
  const webImageResources = join(bundle, 'SDWebImage.bundle')
  if (webImageRoot && webImage) {
    nitroRoots.add(webImageRoot)
    nativeServiceLibraries.push(
      '-framework',
      'ImageIO',
      '-framework',
      'MobileCoreServices',
    )
    for (const source of webImage.sources)
      compile(source, `sdwebimage-${basename(source, '.m')}`, webImage.flags, [
        ...compilerArgs,
        optimize,
        '-DNDEBUG',
      ])
    mkdirSync(webImageResources, { recursive: true })
    copyFileSync(webImage.manifest, join(webImageResources, 'PrivacyInfo.xcprivacy'))
  } else rmSync(webImageResources, { recursive: true, force: true })
  if (guestPreviewRoot) nitroRoots.add(guestPreviewRoot)
  const sqlite = nativeImports.nativeSQLite
    ? sqliteBuildInputs(hostProjectRoot, !plainIOS)
    : null
  if (!sqlite) nativeServiceLibraries.push(...services.linkFlags)
  const nitroModules = new Set<string>()
  const nitroIncludes = join(output, 'nitro-include')
  for (const root of nitroRoots) {
    const options = nitroOptions.get(root)
    const dependency = options?.swiftPackage === 'posthog-ios' ? posthog : undefined
    const inputs = nitroPackageInputs(
      root,
      output,
      services.directory,
      services.nativeFlags,
      !plainIOS,
    )
    const { module } = inputs
    const registration = join(root, 'nitrogen/generated/ios', module + 'Autolinking.mm')
    const isGuestPreview = root === guestPreviewRoot
    const deferred =
      compiled &&
      plainIOS &&
      (isGuestPreview ||
        inputs.swiftSources.some((source) =>
          /^import StoreKit\b/m.test(readFileSync(source, 'utf8')),
        ))
        ? deferredNitroSources(output, module, registration)
        : undefined
    if (isGuestPreview && deferGuestPreview && !deferred)
      throw new Error('missing native factory for the deferred preview')
    if (!sqlite && !deferred) nativeServiceLibraries.push(...inputs.linkFlags)
    const firstObject = objects.length
    if (nitroModules.has(module)) throw new Error(`duplicate Nitro module ${module}`)
    nitroModules.add(module)
    const moduleMap =
      module === 'NitroImage'
        ? nitroPackageModule(root, output, module, inputs.bridgeHeader)
        : undefined
    const bridgeHeader = join(output, module + 'Bridge.h')
    if (!moduleMap)
      writeFileSync(
        bridgeHeader,
        `#import <UIKit/UIKit.h>\n#include ${JSON.stringify(inputs.bridgeHeader)}\n`,
      )
    objects.push(
      await swiftModule(
        toolchain,
        output,
        module,
        inputs.swiftSources,
        [
          ...inputs.swiftFlags,
          ...(dependency?.swiftFlags ?? []),
          ...(options?.debug ? ['-D', 'DEBUG'] : []),
          ...(root === webImageRoot && webImage
            ? ['-I', output, '-I', nitroIncludes, '-I', webImage.includes]
            : []),
          ...(root === guestPreviewRoot && guestFramework
            ? ['-F', dirname(guestFramework)]
            : []),
          ...(moduleMap
            ? ['-I', nitroIncludes, '-import-underlying-module']
            : ['-import-objc-header', bridgeHeader]),
        ],
        [
          inputs.bridgeHeader,
          ...(dependency?.headers ?? []),
          ...(moduleMap ? [moduleMap] : []),
          ...(root === webImageRoot && webImage
            ? [webImage.moduleMap, join(output, 'NitroImage.swiftmodule')]
            : []),
          ...(root === guestPreviewRoot && guestFramework
            ? [join(guestFramework, 'PeachNative')]
            : []),
        ],
      ),
    )
    for (const [index, source] of inputs.sources.entries())
      compile(
        deferred && source === registration ? deferred.factory : source,
        `nitro-${module}-${index}`,
        [...inputs.flags, '-I' + nitroIncludes, '-include', 'UIKit/UIKit.h'],
      )
    if (deferred) {
      const moduleObjects = objects.splice(firstObject)
      deferredNative.push(() =>
        linkDeferredAppleFramework(toolchain, output, module, [
          ...moduleObjects,
          ...inputs.linkFlags,
          ...(isGuestPreview ? guestPreviewLink : []),
        ]),
      )
      compile(deferred.registry, `nitro-${module}-registry`, [
        '-fobjc-arc',
        ...inputs.flags,
      ])
    }
  }
  const generatedSwift = join(output, 'swift-packages')
  if (swiftPackages.length) mkdirSync(generatedSwift, { recursive: true })
  const swiftPM =
    swiftPackages.length > 0
      ? await buildAppleSwiftPMDependencies({
          appRoot: hostProjectRoot,
          swiftPackages: swiftPackages.map(({ directory }) => directory),
          platform: 'ios',
          sdkPath: toolchain.sdkPath,
          target: toolchain.target,
          jobs: slots,
        })
      : undefined
  if (swiftPM) {
    appPackages.swiftFlags.push(...swiftPM.swiftFlags)
    appPackages.inputs.push(...swiftPM.headers)
    appPackages.resources.push(...swiftPM.resources)
    objects.push(...swiftPM.objects)
    nativeServiceLibraries.push(...swiftPM.linkFlags)
    swiftPMFrameworks.push(...swiftPM.frameworks)
  }
  const appSwiftFlags = appSwiftCompileFlags(
    services,
    appPackages,
    swiftPackages.length > 0,
  )
  const appSwiftInputs = [...services.headers, ...appPackages.inputs]
  const packageObjects = await Promise.all(
    swiftPackages.map(async (artifacts) => {
      const module = iosShell!.iosSwiftPackageModule(
        artifacts,
        intentPackages,
        generatedSwift,
      )
      const object = await swiftModule(
        toolchain,
        output,
        module.framework,
        module.sources,
        [...appSwiftFlags, ...module.flags],
        [...appSwiftInputs, ...module.inputs],
      )
      const linkFlags = deferredAppSwiftPackages.get(artifacts.packageId)
      module.compiled(Boolean(linkFlags))
      return { object, module, linkFlags }
    }),
  )
  for (const { object, module, linkFlags } of packageObjects) {
    if (linkFlags)
      deferredNative.push(() =>
        linkDeferredAppleFramework(toolchain, output, module.framework, [
          object,
          ...linkFlags,
        ]),
      )
    else objects.push(object)
  }
  const languageModelSwift = join(dirname(here), 'apple/PeachLanguageModel.swift')
  const appSwift = [
    ...(linksLanguageModel && !runtimeOut ? [languageModelSwift] : []),
    ...hostSwift,
    ...(widgetSources?.hostSwift ?? []),
    ...(headless?.sources ?? []),
    ...(appMain?.endsWith('.swift') ? [appMain] : []),
  ]
  if (appSwift.length) {
    if (nativeCache && plainIOS) {
      objects.push(
        await incrementalSwiftModule(
          toolchain,
          output,
          'PeachApp',
          appSwift,
          appSwiftFlags,
          appSwiftInputs,
          slots,
        ),
      )
    } else {
      objects.push(
        await swiftModule(
          toolchain,
          output,
          'PeachApp',
          appSwift,
          [...appSwiftFlags, ...(headless?.intent?.flags ?? [])],
          [
            ...appSwiftInputs,
            ...(headless?.intent ? [headless.intent.protocolList] : []),
          ],
        ),
      )
    }
  }
  const languageModelInputs: string[] = []
  if (runtimeOut) {
    languageModelInputs.push(
      await swiftModule(
        toolchain,
        output,
        'PeachLanguageModelRuntime',
        [languageModelSwift],
        appSwiftFlags,
        appSwiftInputs,
      ),
      '-weak_framework',
      'FoundationModels',
    )
    runtimeGroupInputs.push({
      requires: ['languageModel'],
      inputs: languageModelInputs,
      otherwise: [],
    })
  }
  if (appMain && !appMain.endsWith('.swift'))
    compile(appMain, 'app-main', ['-fobjc-arc', ...services.flags])
  if (sqlite) {
    for (const [index, source] of sqlite.sources.entries())
      compile(source, 'sqlite-' + index, [...services.flags, ...sqlite.flags])
    compile(sqlite.cSource, 'sqlite-core', [...sqlite.flags, '-x', 'c', '-std=c11'])
  }
  compile(
    join(dirname(here), 'native/jsi/JscRuntime.cpp'),
    'nitro-runtime',
    services.flags,
  )
  compile(join(dirname(here), 'native/PeachNitro.cpp'), 'nitro-registry', services.flags)
  compile(
    join(dirname(here), 'native/PeachHybridView.cpp'),
    'nitro-views',
    services.flags,
  )
  const moduleRegistry = join(dirname(here), 'native/PeachModuleRegistry.cpp')
  const noCallInvoker = ['-DPEACH_NO_REACT_CALL_INVOKER=1']
  if (runtimeOut) {
    const drawingRegistry: string[] = []
    const plainRegistry: string[] = []
    compile(
      moduleRegistry,
      'native-module-registry-drawing',
      services.flags,
      undefined,
      drawingRegistry,
    )
    compile(
      moduleRegistry,
      'native-module-registry',
      [...services.flags, ...(plainIOS ? noCallInvoker : [])],
      undefined,
      plainRegistry,
    )
    runtimeGroupInputs.push({
      requires: ['drawing'],
      inputs: drawingRegistry,
      otherwise: plainRegistry,
    })
  } else
    compile(moduleRegistry, 'native-module-registry', [
      ...services.flags,
      ...(plainIOS && !sqlite && !nativeImports.drawing ? noCallInvoker : []),
    ])
  compile(
    join(dirname(here), 'native/PeachDispatcher.mm'),
    'native-dispatcher',
    services.flags,
  )
  compile(
    join(dirname(here), 'native/PeachSafeArea.mm'),
    'native-safe-area-values',
    services.flags,
  )
  compile(join(dirname(here), 'ios/PeachPlatform.mm'), 'native-platform', [
    ...services.flags,
    ...(plainIOS ? ['-DPEACH_PLAIN_IOS=1'] : []),
  ])
  compile(join(dirname(here), 'ios/PeachAlert.mm'), 'native-alert', [
    '-fobjc-arc',
    ...services.flags,
    ...(plainIOS ? ['-DPEACH_PLAIN_IOS=1'] : []),
  ])
  if (!plainIOS)
    compile(join(one, 'OneNativeSafeAreaContext.m'), 'native-safe-area', services.flags)
  if (process.env.PEACH_HOST_OBJC_SOURCES) {
    const sources: unknown = JSON.parse(
      readFileSync(process.env.PEACH_HOST_OBJC_SOURCES, 'utf8'),
    )
    if (
      !Array.isArray(sources) ||
      !sources.every(
        (source): source is string => typeof source === 'string' && /\.mm?$/.test(source),
      )
    )
      throw new Error(
        'PEACH_HOST_OBJC_SOURCES must name a JSON array of Objective-C source paths',
      )
    for (const [index, source] of sources.entries())
      compile(source, 'app-objc-' + index, services.flags)
  }
  compile(join(dirname(here), 'vector/PeachVector.mm'), 'native-vector', ['-fobjc-arc'])
  // a runtime carries drawing and markdown as link groups the app's graph selects
  if (nativeImports.drawing || runtimeOut) {
    const drawingObjects = runtimeOut ? [] : objects
    const source = join(nativePackageRoot(repo, 'react-native-skia'), 'cpp')
    const includes = [...services.flags, '-I' + source]
    for (const [name, object] of [
      ['PeachDrawing', 'native-drawing'],
      ['PeachDrawingAPI', 'native-drawing-api'],
    ])
      compile(
        join(dirname(here), `apple/${name}.mm`),
        object,
        ['-fobjc-arc', ...includes],
        undefined,
        drawingObjects,
      )
    for (const name of drawingBindingSources)
      compile(
        join(source, name),
        'drawing-' + basename(name, '.cpp'),
        includes,
        undefined,
        drawingObjects,
      )
    compile(
      join(repo, 'packages/peach-preview/ios/PeachSystemFonts.mm'),
      'drawing-system-fonts',
      ['-fobjc-arc', ...includes],
      undefined,
      drawingObjects,
    )
    if (runtimeOut)
      runtimeGroupInputs.push({
        requires: ['drawing'],
        inputs: drawingObjects,
        otherwise: [],
      })
  }
  if (nativeImports.markdown || runtimeOut) {
    const markdownObjects = runtimeOut ? [] : objects
    compile(
      join(dirname(here), 'markdown/host-markdown.cpp'),
      'markdown-host',
      [],
      undefined,
      markdownObjects,
    )
    compile(
      join(dirname(here), 'ios/PeachMarkdown.mm'),
      'native-markdown',
      ['-fobjc-arc'],
      undefined,
      markdownObjects,
    )
    if (runtimeOut)
      runtimeGroupInputs.push({
        requires: ['markdown'],
        inputs: [...markdownObjects, ...markdownLibraries],
        otherwise: [],
      })
  }
  const hasOneKeyboard = nativeServices.includes('OneKeyboard')
  if (linksLanguageModel)
    compile(
      join(dirname(here), 'apple/PeachLanguageModel.mm'),
      'react-language-model',
      ['-fobjc-arc'],
      undefined,
      runtimeOut ? languageModelInputs : objects,
    )
  compile(join(dirname(here), 'apple/PeachPasskeys.mm'), 'react-passkeys', ['-fobjc-arc'])
  if (linksWebGPU || runtimeOut) {
    const webgpuInputs = runtimeOut ? [] : objects
    compile(
      join(repo, 'packages/peach-engine/core-abi/gpu/webgpu_jsc.mm'),
      'react-webgpu-jsc',
      ['-fobjc-arc', '-DPEACH_WEBGPU_HOST_LAYERS=1'],
      undefined,
      webgpuInputs,
    )
    compile(
      join(repo, 'packages/peach-engine/core-abi/gpu/dawn_platform.cpp'),
      'react-dawn-platform',
      [],
      undefined,
      webgpuInputs,
    )
    if (runtimeOut)
      runtimeGroupInputs.push({
        requires: ['webgpu'],
        inputs: webgpuInputs,
        otherwise: [],
      })
  }
  compile(join(dirname(here), 'native/PeachHostLoop.cpp'), 'react-host-loop')
  for (const { source, flags: hostFlags, requires } of iosHostSources({
    plainIOS,
    linksWebView: linksWeb || Boolean(runtimeOut),
    linksWebGPU: linksWebGPU || Boolean(runtimeOut),
    linksPhysics: linksPhysics || Boolean(runtimeOut),
    linksKtx2: linksKtx2 || Boolean(runtimeOut),
    linksGameAudio: linksGameAudio || Boolean(runtimeOut),
    linksVideo: linksVideo || Boolean(runtimeOut),
    linksMedia: linksMedia || Boolean(runtimeOut),
    hasOneKeyboard,
    simulatorTestSession: mode === 'ios-simulator',
    useHostMain: !appMain,
    markdown: nativeImports.markdown,
    sqliteIncludeDir: sqlite?.includeDir,
    drawing: nativeImports.drawing,
    headless: Boolean(headless),
    oneHeaders: one,
  })) {
    const path = join(dirname(here), `ios/${source}.mm`)
    const label = 'react-' + source
    if (deferSwiftUI && source === 'PeachSwiftUI') {
      compile(
        path,
        label,
        ['-fobjc-arc', ...serviceCompileFlags, ...hostFlags],
        flags,
        swiftUIInputs,
      )
      compile(join(dirname(here), 'ios/PeachSwiftUILink.mm'), 'react-PeachSwiftUILink', [
        '-fobjc-arc',
        ...serviceCompileFlags,
        ...hostFlags,
      ])
      continue
    }
    if (!runtimeOut) {
      compile(path, label, ['-fobjc-arc', ...serviceCompileFlags, ...hostFlags])
      continue
    }
    const commonFlags = [...services.flags, ...hostFlags].filter(
      (flag) => !isIOSHostVariantFlag(flag),
    )
    const variants = iosHostLinkVariants(
      readFileSync(path, 'utf8'),
      Object.keys(oneLinkGroupCatalog.groups),
      requires,
    )
    for (const { requires, excludes, flags } of variants) {
      if (!requires.length && !excludes.length) {
        compile(path, label, ['-fobjc-arc', ...commonFlags, ...flags])
        continue
      }
      const inputs: string[] = []
      compile(
        path,
        label + '-link-' + (requires.join('-') || 'base'),
        ['-fobjc-arc', ...commonFlags, ...flags],
        undefined,
        inputs,
      )
      runtimeGroupInputs.push({ requires, excludes, inputs, otherwise: [] })
    }
  }
}
if (library) {
  writeFileSync(
    join(output, 'compile-flags.json'),
    JSON.stringify({ compiler, flags: [...flags, ...engineChecks] }),
  )
  await drainCompileQueue()
  const archive = join(output, windows ? 'peach-core.lib' : 'libpeach-core.a')
  const archiveReceiptFile = archive + '.inputs'
  const archiveHash = createHash('sha256').update(
    JSON.stringify([
      directHostDispatch,
      libraryUsesExports,
      windows,
      nativeArchiver,
      riveLabels.size > 0 ? 'rive-bundle-v2' : '',
      pdfObjects.length
        ? readFileSync(upstreamManifests.pdfium, 'utf8') +
          readFileSync(join(here, 'pdfium.ts'), 'utf8')
        : '',
    ]),
  )
  for (const object of [...objects, ...pdfObjects]) {
    const receiptPath = object + '.inputs'
    archiveHash
      .update(basename(object))
      .update('\0')
      .update(
        existsSync(receiptPath)
          ? readFileSync(receiptPath, 'utf8')
          : readFileSync(object),
      )
      .update('\0')
  }
  for (const extraLib of [...markdownLibraries, ...drawingLibraries]) {
    archiveHash
      .update(basename(extraLib))
      .update('\0')
      .update(readFileSync(extraLib))
      .update('\0')
  }
  if (libraryUsesExports) {
    for (const dir of [native, dirname(here)]) {
      for (const file of readdirSync(dir, { recursive: true, encoding: 'utf8' })
        .filter((name) => name.endsWith('.h') && basename(name).startsWith('peach_core'))
        .sort()) {
        archiveHash
          .update(file)
          .update('\0')
          .update(readFileSync(join(dir, file)))
          .update('\0')
      }
    }
  }
  const archiveReceipt = archiveHash.digest('hex')
  if (
    existsSync(archive) &&
    existsSync(archiveReceiptFile) &&
    readFileSync(archiveReceiptFile, 'utf8') === archiveReceipt
  ) {
    console.log(archive)
    process.exit(0)
  }
  if (directHostDispatch) {
    const gate = checkHostImports(objects)
    const failure = formatHostImportGateFailure(gate)
    if (failure) throw new Error(failure)
    console.log(
      `host-import gate: ${gate.required.length} required, ${gate.defined.length} native answers, 0 missing, 0 pending stubs`,
    )
  }
  if (libraryUsesExports) {
    const prefix = process.platform === 'darwin' ? '_' : ''
    const table = engineExports(
      [native, dirname(here)],
      [...objects, ...markdownLibraries],
      prefix,
    )
    if (directHostDispatch && table.pending.length) {
      throw new Error(
        `direct-dispatch build has ${table.pending.length} pending engine symbol(s):\n  ${table.pending.join('\n  ')}`,
      )
    }
    writeFileSync(
      join(output, 'exports.cpp'),
      exportTableSource(table.exports, table.pending, prefix),
    )
    console.log(
      `export table: ${table.exports.length} exports, ${table.pending.length} pending symbols; ${table.unsupported.length} take a type no number carries: ${table.unsupported.join(', ')}`,
    )
    compileQueue.length = 0
    compile(join(output, 'exports.cpp'), 'exports')
    await drainCompileQueue()
  }
  if (riveLabels.size > 0 && !windows) {
    // isolate rive-runtime and its yoga/harfbuzz/sheenbidi forks into one relocatable
    // object exporting only peach_rive_abi so their symbols never collide with host yoga/harfbuzz
    const riveObjs: string[] = []
    const otherObjs: string[] = []
    for (const file of objects) {
      if (riveLabels.has(basename(file, '.o'))) riveObjs.push(file)
      else otherObjs.push(file)
    }
    if (riveObjs.length > 0) {
      const riveBundle = join(output, 'rive-bundle.o')
      rmSync(riveBundle, { force: true })
      if (process.platform === 'darwin') {
        const rsp = join(output, 'rive-bundle.filelist')
        writeFileSync(rsp, riveObjs.join('\n') + '\n')
        run('ld', [
          '-r',
          '-exported_symbol',
          '_peach_rive_abi',
          '-o',
          riveBundle,
          '-filelist',
          rsp,
        ])
      } else {
        const rsp = join(output, 'rive-bundle.rsp')
        writeFileSync(rsp, riveObjs.map((f) => JSON.stringify(f)).join('\n') + '\n')
        const ldBin = existsSync(join(dirname(compiler), 'ld.lld'))
          ? join(dirname(compiler), 'ld.lld')
          : 'ld'
        const objcopyBin = existsSync(join(dirname(compiler), 'llvm-objcopy'))
          ? join(dirname(compiler), 'llvm-objcopy')
          : 'objcopy'
        run(ldBin, [
          ...(ldBin === 'ld' ? [] : ['--threads=' + slots]),
          '-r',
          '-o',
          riveBundle,
          '@' + rsp,
        ])
        // localize only rive's forked yoga/harfbuzz/sheenbidi symbols so C++ std COMDAT
        // groups still deduplicate normally during final link
        run(objcopyBin, [
          '--wildcard',
          '--localize-symbol=YG*',
          '--localize-symbol=_ZN8facebook4yoga*',
          '--localize-symbol=_ZN4yoga*',
          '--localize-symbol=hb_*',
          '--localize-symbol=_Z*hb_*',
          '--localize-symbol=SB*',
          riveBundle,
        ])
      }
      objects.length = 0
      objects.push(...otherObjs, riveBundle)
    }
  }
  if (pdfObjects.length) {
    const bundle = join(output, 'pdf-bundle.o')
    await bundlePdfHost(pdfObjects, bundle, slots)
    objects.push(bundle)
  }
  if (windows) {
    const response = join(output, 'archive.rsp')
    const builtins = execFileSync(
      compiler,
      ['--rtlib=compiler-rt', '--print-libgcc-file-name'],
      { encoding: 'utf8' },
    ).trim()
    writeFileSync(
      response,
      [...objects, ...pathopsObjects, builtins].map((file) => `"${file}"`).join('\n'),
    )
    run('llvm-lib', ['/nologo', '/out:' + archive, '@' + response])
  } else if (nativeArchiver === 'libtool')
    run(nativeArchiver, [
      '-static',
      '-o',
      archive,
      ...objects,
      ...markdownLibraries,
      ...drawingLibraries,
    ])
  else {
    const script = [
      'CREATE ' + archive,
      ...objects.map((file) => 'ADDMOD ' + file),
      ...[...markdownLibraries, ...drawingLibraries].map((file) => 'ADDLIB ' + file),
      'SAVE',
      'END',
      '',
    ].join('\n')
    const result = spawnSync(nativeArchiver, ['-M'], {
      input: script,
      stdio: ['pipe', 'inherit', 'inherit'],
    })
    if (result.status !== 0)
      throw result.error ?? new Error('could not archive the native core')
  }
  writeFileSync(archiveReceiptFile, archiveReceipt)
  console.log(archive)
  process.exit(0)
}
// native hosts call these; no TypeScript client does, so the wasm keeps their code only
// where the core itself reaches it
const nativeHostExports = new Set([
  'peach_txn_reserve',
  'peach_core_set_nested_scroll_handler',
  'peach_core_drain_surface_events',
  'peach_core_set_gesture_host',
  'peach_core_negotiate_responder',
  'peach_node_set_picture',
  'peach_keyboard_notify',
  'peach_focus_set_client',
  'peach_focus_set_native_handler',
  'peach_selection_highlights',
  'peach_text_selectable',
  'peach_text_selection_scope',
  'peach_text_paragraph_text',
  'peach_text_paragraph_caret',
  'peach_text_paragraph_rects',
  'peach_selection_handles',
  'peach_selection_copy',
  'peach_selection_dragging',
  'peach_accessibility_live_content',
  'peach_core_set_leaf_measurer',
  'peach_leaf_invalidate',
  'peach_list_scroll_following',
  'peach_list_scroll_seek',
  'peach_list_scroll_seek_frame',
  'peach_list_scroll_seek_stop',
  'peach_list_scroll_joins_end',
  'peach_web_set_platform_color',
  'peach_closure_transform_origin',
  'peach_core_atom_string',
  'peach_font_read',
  'peach_text_record_read',
  'peach_text_range_rects',
  'peach_core_font_registered',
  'peach_core_text_invalidate',
  'peach_css_platform_colors',
  'peach_css_platform_fonts',
  'peach_css_titlebar_area',
  'peach_css_set_dom_capabilities',
])
const abiExports = [
  '../native/core/peach_core.h',
  '../native/core/peach_core_gesture.h',
  '../native/core/peach_core_keyboard.h',
  '../native/core/peach_core_focus.h',
  '../native/core/peach_core_dom_text.h',
  '../native/core/peach_core_dom_route.h',
  '../native/core/peach_core_paint.h',
  '../native/core/peach_core_vector.h',
  '../native/core/peach_core_accessibility.h',
  'peach_core_leaf.h',
  '../native/core/peach_core_list.h',
  '../native/core/peach_core_value.h',
  'web/peach_core_web.h',
  light ? 'light/peach_core_light.h' : '../native/core/peach_core_closure.h',
  ...(light
    ? []
    : ['../native/core/peach_core_text.h', '../native/core/peach_core_css.h']),
  ...(webgpu ? ['peach_core_gpu.h'] : []),
]
  .flatMap((header) => [
    ...readFileSync(join(dirname(here), header), 'utf8').matchAll(
      /^[ \t]*(?!static\b)(?:[A-Za-z_]\w*[ \t*]+)+(peach_\w+)\([^;{}]*\)\s*;/gm,
    ),
  ])
  .map(([, name]) => name)
  .filter((name) => name !== 'peach_node_css_class_text_style')
  .filter(
    (name) =>
      !(wasm && nativeHostExports.has(name)) &&
      name !== 'peach_closure_motion_presenter' &&
      name !== 'peach_closure_property_motion_presenter' &&
      name !== 'peach_core_set_text_shaper',
  )
abiExports.push(
  // device hosts supply native peers, native text shaping and motion presentation.
  'peach_layers_node',
  'peach_mount_layout_batch_begin',
  'peach_mount_layout_batch_end',
  'peach_mount_frame',
  'peach_mount_next_frame',
  'peach_mount_measure_layout',
  'peach_mount_hit_test',
  'peach_mount_scroll_at',
  'peach_mount_hit_test_in_root',
  'peach_mount_hit_slop_contains',
  'peach_mount_input_highlight',
  'peach_mount_virtual_view',
  'peach_scroll_host',
  'peach_scroll_report',
  'peach_scroll_nodes',
  'peach_scroll_owner',
  ...(wasm && app === 'abi' ? ['peach_list_plan_read'] : []),
)
if (webgpu)
  abiExports.push(
    'peach_webgpu_bootstrap',
    'peach_webgpu_resolve_future',
    'peach_webgpu_reject_future',
    'peach_webgpu_import',
    'peach_webgpu_ref',
    'peach_webgpu_release',
    'peach_webgpu_canvas_texture',
    'peach_web_gpu_attach',
    'peach_web_gpu_compose_canvas',
    'peach_web_gpu_content_compose_canvas',
    'peach_web_gpu_layer_acquire',
    'peach_web_gpu_tree_create',
    'peach_web_gpu_tree_release',
    'peach_web_gpu_commit_browser_tree',
    'peach_web_gpu_tree_compose_canvas',
    'peach_web_gpu_tree_state',
    'peach_web_gpu_frame_compose',
    'peach_web_gpu_drain_input',
    'peach_worklet_lower',
    'peach_value_input',
  )
if (rasterAbi || webgpu) abiExports.push('peach_web_pack_css_color')
// the closure core's motion extension (peach_core_closure.h) needs no painter
if (light)
  abiExports.push(
    'peach_closure_motion',
    'peach_closure_scroll_motion',
    'peach_txn_replace_style',
  )
const archives = (light ? [] : readdirSync(libraries))
  .filter(
    (name) =>
      /^lib.*\.a$/.test(name) &&
      !/allocator|raw_ptr|skottie|sksg|skresources|skparagraph/.test(name) &&
      name !== 'libtint_combined.a',
  )
  .map((name) => join(libraries, name))
objects.push(...pathopsObjects)
if (wasm && !light) {
  const includes = join(output, 'include')
  ensureNativeIncludeLink(join(includes, 'modules/canvaskit/peach'), native)
  // image load code can favor size while the sampled frame path stays optimized for speed
  const sizeOptimizedObjects = [
    'obj/src/core/core.SkMipmapHQDownSampler.o',
    'obj/third_party/externals/libjpeg-turbo/src/libjpeg.jdcolor.o',
    'obj/third_party/externals/libjpeg-turbo/src/libjpeg12.jdcolor.o',
    'obj/third_party/externals/libjpeg-turbo/src/libjpeg16.jdcolor.o',
    'obj/third_party/externals/libjpeg-turbo/src/libjpeg.jdinput.o',
    'obj/third_party/externals/libjpeg-turbo/src/libjpeg.jdmarker.o',
    'obj/third_party/externals/libpng/libpng.pngread.o',
    'obj/third_party/externals/libpng/libpng.pngtrans.o',
    'obj/third_party/externals/libpng/libpng.pngrtran.o',
    'obj/third_party/externals/libpng/libpng.pngrutil.o',
    'obj/third_party/externals/libwebp/src/dsp/libwebp.yuv.o',
    'obj/third_party/externals/libwebp/src/dsp/libwebp.upsampling.o',
    'obj/third_party/externals/libwebp/src/dsp/libwebp.dec_sse2.o',
  ]
  const sharedZlibObject =
    'obj/third_party/externals/freetype/src/gzip/libfreetype2.ftgzip.o'
  const pngCommonObject = 'obj/third_party/externals/libpng/libpng.png.o'
  const isolatedObjects = [
    ...(rasterAbi && !stage ? [sharedZlibObject, ...sizeOptimizedObjects] : []),
    'obj/src/core/core.SkScalerContext.o',
    'obj/src/ports/typeface_freetype.SkFontHost_FreeType.o',
    'obj/third_party/externals/freetype/src/base/libfreetype2.ftbase.o',
    'obj/third_party/externals/freetype/src/sfnt/libfreetype2.sfnt.o',
    pngCommonObject,
    'obj/third_party/externals/libpng/libpng.pngerror.o',
    // png and jpeg codec error paths use the wasm exception model
    'obj/src/codec/png_decode_libpng.SkPngCodec.o',
    ...(stage
      ? ['obj/src/codec/libskia.SkCodec.o']
      : [
          'obj/src/codec/jpeg_decode.SkJpegCodec.o',
          'obj/src/codec/jpeg_decode.SkJpegUtility.o',
        ]),
  ]
  const commandsResult = spawnSync(
    join(skia, 'third_party/ninja/ninja'),
    ['-C', libraries, '-t', 'commands', ...isolatedObjects],
    { encoding: 'utf8', maxBuffer: 64 * 1024 * 1024 },
  )
  if (commandsResult.status !== 0) throw new Error(commandsResult.stderr)
  const commandLines = commandsResult.stdout.split('\n')
  const commandByTarget = new Map<string, string>()
  for (const line of commandLines) {
    const marker = line.lastIndexOf(' -o ')
    if (marker < 0 || !line.includes(' -c ')) continue
    commandByTarget.set(line.slice(marker + 4), line)
  }
  for (const original of isolatedObjects) {
    const command = commandByTarget.get(original)
    if (!command || /["']/.test(command)) throw new Error('unsupported compiler command')
    const argv = (command.match(/(?:\\.|[^\s])+/g) ?? []).map((word) =>
      word.replaceAll(/\\(.)/g, '$1'),
    )
    const executable = argv.shift()
    if (!executable) throw new Error('missing compiler')
    const target = join(output, 'isolated-' + original.split('/').at(-1))
    const args: string[] = []
    let rawSource = ''
    for (let index = 0; index < argv.length; ++index) {
      if (argv[index] === '-MD') continue
      if (argv[index] === '-MF' || argv[index] === '-o') {
        index++
        continue
      }
      if (argv[index] === '-c') {
        rawSource = argv[++index] ?? ''
        continue
      }
      args.push(argv[index]!)
    }
    if (!rawSource) throw new Error(`missing source for ${original}`)
    const sourceFlags = ['-I' + here, '-I' + includes, ...args]
    const extraFlags = [
      ...(rasterAbi &&
      !stage &&
      (original === pngCommonObject || sizeOptimizedObjects.includes(original))
        ? ['-Oz']
        : []),
      ...(original === sharedZlibObject
        ? [
            '-DFT_CONFIG_OPTION_SYSTEM_ZLIB',
            '-I' + join(skia, 'third_party/externals/zlib'),
          ]
        : []),
      ...(original.endsWith('libskia.SkCodec.o')
        ? [
            '-USK_CODEC_DECODES_JPEG',
            '-USK_CODEC_DECODES_WEBP',
            '-USK_CODEC_DECODES_GIF',
            '-USK_HAS_WUFFS_LIBRARY',
          ]
        : []),
      '-sSUPPORT_LONGJMP=wasm',
    ]
    isolatedQueue.push({
      executable,
      source: resolve(libraries, rawSource),
      target,
      sourceFlags,
      extraFlags,
    })
    objects.push(target)
  }
}
const binary = ios
  ? join(bundle, 'PeachCoreHost')
  : join(
      output,
      mode === 'native' ? app : wptTextHinting ? 'abi-wpt.wasm' : app + '.wasm',
    )
mkdirSync(dirname(binary), { recursive: true })
if (react) buildHostScript()
// these objects supply skia's icu data and lookup before the archive is searched.
if (compiled || runtimeOut) {
  const icu = writeSkiaICUSources(skia, output)
  const object = join(output, 'skia-icu-blob.o')
  run(compiler, [...compilerArgs, '-c', icu.assembly, '-o', object])
  objects.push(object)
  compile(icu.lookup, 'skia-icu-udata', icu.lookupFlags)
}
const bunProgram =
  devURL && react
    ? (await import('../ios/assemble')).prepareIOSDevProgram({
        engineObject,
        compiler: bunCompiler,
        sdk,
        output,
        inspect,
        globals: join(dirname(here), 'ios/globals.ts'),
      })
    : null
let engineLink = engineObject
const bundledEngine = join(bundle, 'Frameworks/BunEngine.framework')
if (react && devURL && mode === 'ios-simulator') {
  const sdkSettings = readFileSync(join(sdkPath, 'SDKSettings.json'), 'utf8')
  const portableCompilerArgs = compilerArgs.map((arg) =>
    arg === sdkPath ? '<sdk>' : arg,
  )
  const key = createHash('sha256')
    .update(
      JSON.stringify([
        compiler,
        version.stdout.split('\n')[0] ?? version.stdout,
        portableCompilerArgs,
        sdkSettings,
      ]),
    )
    .update(readFileSync(engineObject))
    .digest('hex')
    .slice(0, 16)
  const cachedEngine = await storedModule(
    'bun-dev-engine-' + sdk,
    key,
    ['framework'],
    async (directory) => {
      const framework = join(directory, 'BunEngine.framework')
      const library = join(framework, 'BunEngine')
      mkdirSync(framework, { recursive: true })
      run(compiler, [
        ...compilerArgs,
        '-dynamiclib',
        // the engine locates its program through the main executable's header
        '-Wl,-U,__mh_execute_header',
        '-Wl,-install_name,@rpath/BunEngine.framework/BunEngine',
        // icu reads the host time zone through core foundation
        '-framework',
        'CoreFoundation',
        engineObject,
        '-o',
        library,
      ])
      writeFileSync(
        join(framework, 'Info.plist'),
        `<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>dev.one.bun-engine</string>
<key>CFBundleExecutable</key><string>BunEngine</string>
<key>CFBundlePackageType</key><string>FMWK</string>
<key>CFBundleVersion</key><string>1</string>
</dict></plist>`,
      )
      run('codesign', ['-f', '-s', '-', framework])
      return { framework: [framework] }
    },
  )
  const cachedFramework = cachedEngine.framework[0]!
  const receipt = join(output, 'bun-dev-engine.inputs')
  const changed =
    !existsSync(bundledEngine) ||
    !existsSync(receipt) ||
    readFileSync(receipt, 'utf8') !== key
  if (changed) {
    rmSync(bundledEngine, { recursive: true, force: true })
    mkdirSync(dirname(bundledEngine), { recursive: true })
    cpSync(cachedFramework, bundledEngine, {
      recursive: true,
      mode: fsConstants.COPYFILE_FICLONE,
    })
    writeFileSync(receipt, key)
  }
  engineLink = join(bundledEngine, 'BunEngine')
} else if (react) rmSync(bundledEngine, { recursive: true, force: true })
// the app loads its sanitizer runtime from its own Frameworks.
if (ios && sanitize) {
  const runtime = `libclang_rt.${sanitize === 'tsan' ? 'tsan' : 'asan'}_ios${mode === 'ios' ? '' : 'sim'}_dynamic.dylib`
  const resources = execFileSync(compiler, [...compilerArgs, '-print-resource-dir'], {
    encoding: 'utf8',
  }).trim()
  mkdirSync(join(bundle, 'Frameworks'), { recursive: true })
  copyFileSync(
    join(resources, 'lib/darwin', runtime),
    join(bundle, 'Frameworks', runtime),
  )
}

const target = ios ? join(output, 'linked', basename(binary)) : binary
mkdirSync(dirname(target), { recursive: true })
await drainCompileQueue()
const deferredLibraries = await Promise.all(deferredNative.map((link) => link()))
const deferredExports = new Set(deferredLibraries.flatMap(({ exports }) => exports))
const deferredFrameworks = [
  ...deferredLibraries.map(({ framework }) => framework),
  ...swiftPMFrameworks,
]
reportIOSPhase('prepare native host', nativeHostStarted)
reportIOSPhase('prepare native components')
if (directHostDispatch) {
  const gate = checkHostImports(objects)
  const failure = formatHostImportGateFailure(gate)
  if (failure) throw new Error(failure)
  console.log(
    `host-import gate: ${gate.required.length} required, ${gate.defined.length} native answers, 0 missing`,
  )
}
const linkObjects = objects.filter((object) => !engineLabels.has(basename(object, '.o')))
if (archivedCoreObjects.length) {
  const archive = join(output, 'libpeach-core.a')
  rmSync(archive, { force: true })
  run(
    nativeArchiver,
    nativeArchiver === 'libtool'
      ? ['-static', '-o', archive, ...archivedCoreObjects]
      : ['rcs', archive, ...archivedCoreObjects],
  )
  linkObjects.push(archive)
}
if (engineLabels.size) {
  // the closure owns the core ABI; pull only the engine objects it references
  const archive = join(output, 'libpeach-engine.a')
  const members = objects.filter((object) => engineLabels.has(basename(object, '.o')))
  rmSync(archive, { force: true })
  run(
    nativeArchiver,
    nativeArchiver === 'libtool'
      ? ['-static', '-o', archive, ...members]
      : ['rcs', archive, ...members],
  )
  linkObjects.push(archive)
}
const gameAudioFrameworks = ['-framework', 'AVFAudio', '-framework', 'AudioToolbox']
if (runtimeOut) {
  const avFrameworks = ['-framework', 'AVFoundation', '-framework', 'CoreVideo']
  runtimeGroupInputs.push(
    { requires: ['video'], inputs: avFrameworks, otherwise: [] },
    {
      requires: ['media'],
      excludes: ['video'],
      inputs: avFrameworks,
      otherwise: [],
    },
    { requires: ['gameAudio'], inputs: gameAudioFrameworks, otherwise: [] },
  )
}
const iosReactFrameworks = [
  'UIKit',
  ...(linksWeb && !runtimeOut ? ['WebKit'] : []),
  'Accessibility',
  ...((linksVideo || linksMedia) && !runtimeOut ? ['AVFoundation', 'CoreVideo'] : []),
  'CoreFoundation',
  'CoreGraphics',
  'CoreText',
  'Foundation',
  'IOSurface',
  'Metal',
  'QuartzCore',
].flatMap((name) => ['-framework', name])
const nativeLinkInputs = (() => {
  const seen = new Set<string>()
  return [
    ...simulatorEntitlements,
    ...linkObjects,
    ...nativeServiceLibraries,
    ...[...deferredExports].map((name) => '-Wl,-exported_symbol,' + name),
    // the asan runtime finds the ios host's default options by name.
    ...(ios && sanitize === 'asan,ubsan' && [...deferredExports].length
      ? ['-Wl,-exported_symbol,___asan_default_options']
      : []),
    ...(runtimeOut ? [] : markdownLibraries),
    ...drawingLibraries,
    ...(!runtimeOut && ios && react && linksGameAudio ? gameAudioFrameworks : []),
    ...appPackages.linkFlags.filter((flag) => !deferredAppSwiftLinkFlags.has(flag)),
    ...(deferGuestPreview ? [] : guestPreviewLink),
    ...archives,
    ...(react
      ? [
          engineLink,
          '-Wl,-order_file,' + startupOrder,
          ...(deferSwiftUI ? [] : ['-framework', 'SwiftUI']),
          ...(linksLanguageModel && !runtimeOut
            ? ['-weak_framework', 'FoundationModels']
            : []),
          '-Wl,-rpath,@executable_path/Frameworks',
        ]
      : []),
  ].filter((input) => {
    if (!input.startsWith('/')) return true
    if (seen.has(input)) return false
    seen.add(input)
    return true
  })
})()
if (compiled) {
  if (linksWebGPU)
    await bundleMetalLibraries(
      bundle,
      sdk,
      readFileSync(sdkSettings, 'utf8'),
      join(hostProjectRoot, 'metal-shaders.json.br'),
    )
  else
    rmSync(join(bundle, 'PeachMetalLibraries'), {
      recursive: true,
      force: true,
    })
  reportIOSPhase('archive native link inputs and Metal libraries')
  const link = {
    inputs: [...sanitizerLink, ...nativeLinkInputs, ...iosReactFrameworks],
    resources: appPackages.resources,
    guestFramework,
    deferredFrameworks,
  }
  await assembleCompiledIOS(link)
  if (nativeCache) {
    if (nativeLinkSources() === cachedSources) nativeCache.write(link)
    else
      console.log(
        `iOS ${sdk}: native sources changed during the build; link receipt skipped`,
      )
  }
  console.log(bundle)
  process.exit(0)
}
if (runtimeOut) {
  if (!runtimeSdkBindings) throw new Error('A One runtime needs its SDK bindings')
  console.log(
    writeAppleRuntime(runtimeOut, {
      sdk,
      abi: readCoreABI(join(native, 'core/peach_core.h')),
      deploymentTarget: iosDeploymentTarget,
      compiler: bunCompiler,
      engineObject,
      hostScript,
      imageTool: iosShell?.compileIOSAppImageTool(join(output, 'prepare-image')),
      inputs: [...nativeLinkInputs, ...iosReactFrameworks],
      services: nativeServices,
      sdkFrameworks: nativeImports.oneSdkFrameworks,
      ...runtimeSdkBindings,
      serviceInputs: runtimeServiceInputs,
      groupInputs: runtimeGroupInputs,
      compileKit: runtimeCompileKit,
      features: [
        'nativeModules',
        'bundledAssets',
        ...(plainIOS ? ['plainIOS'] : ['reactNative']),
        'markdown',
        'drawing',
        'physics',
        'ktx2',
        'gameAudio',
        // the App Intents dispatch contract: OneAppIntents in OneSwiftPackages,
        // with cancellation and end reports
        'appIntents',
      ],
      reactNativeVersion: plainIOS
        ? undefined
        : JSON.parse(
            readFileSync(join(repo, 'node_modules/react-native/package.json'), 'utf8'),
          ).version,
    }),
  )
  process.exit(0)
}
const linkArgs = [
  ...flags,
  ...sanitizerLink,
  ...nativeLinkInputs,
  ...(mode === 'native' && process.platform === 'linux'
    ? ['-Wl,--gc-sections', '-lpthread', '-ldl', '-lm']
    : !wasm
      ? [
          '-Wl,-dead_strip',
          ...[
            ...(ios
              ? ['UIKit', 'Accessibility', ...(!react ? ['WebKit'] : [])]
              : ['Cocoa', 'IOKit']),
            ...(react ? ['AVFoundation', 'CoreVideo'] : []),
            'CoreFoundation',
            'CoreGraphics',
            'CoreText',
            'Foundation',
            'IOSurface',
            'Metal',
            'QuartzCore',
          ].flatMap((name) => ['-framework', name]),
        ]
      : !wasm
        ? [
            '-Wl,-dead_strip',
            ...[
              ...(ios ? ['UIKit', 'WebKit', 'Accessibility'] : ['Cocoa', 'IOKit']),
              ...(ios && react ? ['AVFoundation', 'CoreVideo'] : []),
              'CoreFoundation',
              'CoreGraphics',
              'CoreText',
              'Foundation',
              'IOSurface',
              'Metal',
              'QuartzCore',
            ].flatMap((name) => ['-framework', name]),
          ]
        : [
            '--no-entry',
            '-sSTANDALONE_WASM=1',
            ...(webgpu
              ? [
                  '-mreference-types',
                  '-Wl,--wrap=emscripten_get_now,--wrap=__wasi_clock_time_get',
                ]
              : []),
            '-sFILESYSTEM=0',
            '-sALLOW_MEMORY_GROWTH=1',
            '-sALLOW_TABLE_GROWTH=1',
            '-sSUPPORT_LONGJMP=wasm',
            '-sINITIAL_MEMORY=32MB',
            '-sSTACK_SIZE=2MB',
            '-sERROR_ON_UNDEFINED_SYMBOLS=1',
            ...(app === 'abi' || stage || light
              ? [...new Set(abiExports), 'malloc', 'free'].map(
                  (name) => '-Wl,--export=' + name,
                )
              : [
                  'init',
                  'tick',
                  'pointer',
                  'pixels',
                  'width',
                  'height',
                  'scale',
                  'state',
                  'alloc',
                  'dispose',
                ].map((name) => '-Wl,--export=app_' + name)),
          ]),
  '-o',
  target,
]
const linkEnvironment = wasm
  ? {
      ...process.env,
      BINARYEN_CORES: String(
        Math.min(slots, 16, Number(process.env.BINARYEN_CORES) || slots),
      ),
      EMCC_CORES: String(Math.min(slots, 16, Number(process.env.EMCC_CORES) || slots)),
    }
  : process.env
const wasmOptBin = join(dirname(compiler), '../bin/wasm-opt')
const wasmOptFlags = [
  '--enable-simd',
  '--enable-exception-handling',
  '--enable-tail-call',
  '--enable-bulk-memory',
  '--enable-mutable-globals',
  '--enable-sign-ext',
  '--enable-nontrapping-float-to-int',
  '--enable-reference-types',
  '--enable-multivalue',
  '--merge-similar-functions',
  '-Oz',
  '--converge',
  '--strip-debug',
  '--strip-producers',
]
let wasmLinkCacheKey: string | undefined
let cachedWasmHit: { brotliBytes?: number } | null = null
if (wasm && !bunProgram) {
  const linkPortable = portablePaths([
    [output, '<out>'],
    [repo, '<repo>'],
    [libraries, '<wasm-libs>'],
    [skia, '<skia>'],
  ])
  const hash = createHash('sha256').update(
    JSON.stringify([
      1,
      mode,
      app,
      wptTextHinting,
      rasterAbi,
      linkPortable.tokenize(compiler),
      version.stdout.split('\n')[0] ?? version.stdout,
      process.env.EMCC_CFLAGS,
      process.env.EM_CONFIG,
      process.env.EMCC_FORCE_STDLIBS,
      process.versions.bun,
      wasmTree ? basename(wasmTree.root) : (externalSkia ?? ''),
      linkArgs.map(linkPortable.tokenize),
      rasterAbi ? wasmOptFlags : [],
    ]),
  )
  if (rasterAbi && existsSync(wasmOptBin))
    hashFileBytes(hash.update('\0opt\0'), wasmOptBin)
  for (const input of nativeLinkInputs) {
    if (!statSync(input, { throwIfNoEntry: false })?.isFile()) continue
    hash.update('\0').update(linkPortable.tokenize(input)).update('\0')
    hashFileBytes(hash, input)
  }
  wasmLinkCacheKey = hash.digest('hex')
  cachedWasmHit = readWasmLinkCache(wasmLinkCacheKey, binary)
}
if (bunProgram) {
  linkAppleProgram({
    sdk,
    sdkPath,
    deploymentTarget: iosDeploymentTarget,
    inputs: [...sanitizerLink, ...nativeLinkInputs, ...iosReactFrameworks],
    program: bunProgram.program,
    binary: target,
  })
} else if (!cachedWasmHit) {
  run(compiler, linkArgs, linkEnvironment)
  if (rasterAbi) {
    // optimize the linked standalone module without renaming its ABI.
    const optimized = join(output, app + '.optimized.wasm')
    run(wasmOptBin, [binary, ...wasmOptFlags, '-o', optimized], linkEnvironment)
    renameSync(optimized, binary)
  }
}
let computedBinaryBrotli: number | undefined
function checkBudget(path: string, budget: number, label: string) {
  const brotli =
    path === binary && cachedWasmHit?.brotliBytes !== undefined
      ? cachedWasmHit.brotliBytes
      : brotliCompressSync(readFileSync(path), {
          params: { [constants.BROTLI_PARAM_QUALITY]: 11 },
        }).length
  if (path === binary) computedBinaryBrotli = brotli
  console.log(`${label} ${brotli} brotli bytes, budget ${budget}`)
  if (brotli > budget)
    throw new Error(
      `${label} is ${brotli} brotli bytes, over its ${budget} budget (web/tier-budgets.ts)`,
    )
}
if (wasm && ((app === 'abi' && !wptTextHinting) || light))
  checkBudget(binary, light ? TIER2_WASM_BROTLI : TIER3_WASM_BROTLI, `${app} wasm`)
if (stage) checkBudget(binary, STAGE_WASM_BROTLI, 'stage wasm')
if (
  wasmLinkCacheKey &&
  (!cachedWasmHit ||
    (computedBinaryBrotli !== undefined && cachedWasmHit.brotliBytes === undefined))
) {
  const wasmSha256 = hashFileBytes(createHash('sha256'), binary).digest('hex')
  writeWasmLinkCache(wasmLinkCacheKey, binary, wasmSha256, computedBinaryBrotli)
}
if (webgpu) {
  const dawnJson = join(skia, 'third_party/externals/dawn/src/dawn/dawn.json')
  const enums = browserWebGpuEnums(JSON.parse(readFileSync(dawnJson, 'utf8')))
  const gluePath = join(output, app + '.js')
  const directPath = join(
    repo,
    'packages/one-runtime/src/globals/browser-webgpu/direct-webgpu.ts',
  )
  const built = await esbuild({
    stdin: {
      contents: `import { prepareDirectWebGpu } from ${JSON.stringify(directPath)};
export const enums = ${JSON.stringify(enums)};
export const prepare = (classes) => prepareDirectWebGpu(enums, classes);
export default { enums, prepare };
`,
      resolveDir: here,
      loader: 'ts',
    },
    bundle: true,
    format: 'esm',
    target: 'es2024',
    minify: true,
    write: false,
  })
  writeFileSync(gluePath, built.outputFiles[0]!.contents)
  checkBudget(gluePath, TIER3_GPU_GLUE_BROTLI, 'webgpu glue')
}
if (iosShell) {
  const toolchainKey = readFileSync(join(sdkPath, 'SDKSettings.json'), 'utf8')
  if (linksWebGPU)
    await bundleMetalLibraries(
      bundle,
      sdk,
      toolchainKey,
      join(hostProjectRoot, 'metal-shaders.json.br'),
    )
  else
    rmSync(join(bundle, 'PeachMetalLibraries'), {
      recursive: true,
      force: true,
    })
  await (
    await import('../ios/assemble')
  ).finishIOSApp({
    artwork: await buildIOSArtwork(toolchainKey),
    bundle,
    binary,
    target,
    output,
    sdk,
    sdkPath,
    iosDeploymentTarget,
    manifest,
    oneApp,
    widgetSources,
    headless,
    intentPackages,
    devURL,
    react,
    compiled,
    bunProgram,
    hostProjectRoot,
    guestFramework,
    deferredFrameworks,
    font: react ? undefined : join(native, '../public/fonts/droid-sans-mono.ttf'),
    resources: appPackages.resources,
    replaceResources: posthogResources,
    nativeAssets: nativeImports.nativeAssets,
    aot: nativeImports.aot,
    moduleContract: nativeImports.moduleContract,
    linksWebGPU,
  })
}
devHost?.write()
console.log(ios ? bundle : binary)
