import { spawn, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  cpSync,
  existsSync,
  mkdirSync,
  readFileSync,
  readdirSync,
  realpathSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { basename, dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { parseArgs } from 'node:util'
import { bundleCoreApp } from '@one/native-engine/bundle-app'
import { enterOneBun } from '../../../../scripts/ops/one-v3-release/host-bun'
import { mapLimit } from '../../../../src/helpers/mapLimit'
import { bunEngineRoot } from '../../../one-native-engine/src/bunEngine'
import { oneNativeSources } from '../../../one-native-engine/src/serviceGraph'
import { compileIOSAppImageTool } from '../../../one-v3/src/build/ios/iosAppShell'
import { generateMacOSApp } from '../../../one-v3/src/build/iosApp'
import { readCoreABI, writeAppleRuntime } from '../apple/runtime'
import {
  buildAppleSwiftPMDependencies,
  buildMacSwiftPMDepsDylib,
} from '../apple/swiftpm-deps'
import {
  cppChecks,
  parseSanitize,
  sanitizerCompileFlags,
  sanitizerLinkFlags,
} from '../build/cpp-checks'
import { macRuntimeFacades, oneRuntimeSdkBindings } from '../build/one-ios-sdk-bindings'
import { nativeSkiaLibraries, nativeSkiaTree } from '../closure/nativeSkia'
import { createObjectCompiler, nativeBuildJobs } from '../closure/objectCompiler'
import { writeSkiaICUSources } from '../closure/skiaICU'
import { drawingBindingSources } from '../drawing/binding-sources'
import { nativeBundleOptions } from '../native/bundle-options'
import { appleNitroModules, nativePackageRoot } from '../native/nitro-build'
import { assembleMacOSApp, prepareMacOSLink } from './assemble'
import { macCoreCompiler } from './compiler'
import {
  distributeMacApp,
  distributeMacAppStore,
  macReleaseOptions,
  macSigningEntitlements,
} from './distribute'
import { macModuleInputs } from './modules-build'
import { compileMacNitroPackages, stageMacNitroHeaders } from './nitro-packages'
import {
  buildMacSwiftPackageDylib,
  macOSSwiftFlags,
  macSwiftPackageHostSources,
  macSwiftPackageSources,
} from './swift-packages'
import { buildMacOneServices } from './swift-services'

const deploymentTarget = '26.0'
const here = dirname(fileURLToPath(import.meta.url))
const abi = dirname(here)
const repo = resolve(abi, '../../..')
const { values } = parseArgs({
  options: {
    entry: { type: 'string' },
    routes: { type: 'string' },
    out: { type: 'string', default: join(repo, 'scripts/tmp/one-mac') },
    main: { type: 'string', default: join(here, 'host.mm') },
    'bundle-id': { type: 'string', default: 'dev.one.core.mac' },
    'url-scheme': { type: 'string', multiple: true },
    'app-name': { type: 'string', default: 'One' },
    'display-name': { type: 'string' },
    'executable-name': { type: 'string' },
    'signing-identity': { type: 'string', default: '-' },
    entitlements: { type: 'string' },
    'provisioning-profile': { type: 'string' },
    resources: { type: 'string' },
    'dev-server': { type: 'string' },
    config: { type: 'string' },
    'runtime-out': { type: 'string' },
    version: { type: 'string' },
    'build-number': { type: 'string' },
    'update-feed': { type: 'string' },
    'package-only': { type: 'boolean' },
    distribution: { type: 'string' },
    category: { type: 'string' },
    sanitize: { type: 'string' },
  },
})
const sanitize = parseSanitize(values.sanitize ?? process.env.PEACH_SANITIZE)
const output = resolve(values.out)
const coreOutput = join(output, 'core')
const appName = values['app-name']
const runtimeOut = values['runtime-out']
if (!values['dev-server'] && !runtimeOut) await enterOneBun()
const skia = process.env.PEACH_CLOSURE_SKIA ?? nativeSkiaTree().skia
const libraries = process.env.PEACH_CLOSURE_LIBS ?? nativeSkiaLibraries('host')
const controls = join(oneNativeSources.apple, 'macos')
const engineRoot = await bunEngineRoot('macos/arm64')
const engine = join(engineRoot, 'macos/arm64')
const devURL = values['dev-server']
  ? new URL('/native.bundle', values['dev-server'])
  : null
if (devURL && devURL.protocol !== 'http:' && devURL.protocol !== 'https:')
  throw new Error('--dev-server requires an http or https URL')
if (
  runtimeOut &&
  (values.entry ||
    values.routes ||
    values.config ||
    values.version ||
    values['build-number'] ||
    values['update-feed'] ||
    values['package-only'] ||
    devURL ||
    values.main !== join(here, 'host.mm'))
)
  throw new Error('Apple runtime packaging requires an app-independent build')
const signingIdentity = values['signing-identity']
if (values.distribution !== undefined && values.distribution !== 'mas')
  throw new Error('--distribution accepts only mas')
const store = values.distribution === 'mas'
const category = values.category
if (category !== undefined && !/^public\.app-category\.[a-z-]+$/.test(category))
  throw new Error('--category requires a public.app-category identifier')
if (store && !category) throw new Error('a Mac App Store build requires --category')
const desktopHelper = Boolean(
  values['package-only'] &&
  values['bundle-id'] === 'dev.contrast.peach-desktop.workspace',
)
const desktopChannel = desktopHelper
  ? (process.env.PEACH_DESKTOP_CHANNEL ?? '')
  : undefined
const release = macReleaseOptions(
  values.version,
  values['build-number'],
  values['update-feed'],
  store,
  desktopChannel,
  desktopHelper,
)
if (values['package-only'] && !release)
  throw new Error('--package-only requires a release build')
if (release && (signingIdentity === '-' || devURL))
  throw new Error('Mac distribution requires a compiled app and a distribution identity')
if (values.routes && values.entry) throw new Error('provide either --routes or --entry')
const config = await nativeBundleOptions(
  values.config,
  process.env.PEACH_HOST_PROJECT_ROOT ?? repo,
)
mkdirSync(output, { recursive: true })
const app =
  !runtimeOut && values.routes
    ? await generateMacOSApp(
        config.projectRoot,
        output,
        values.routes,
        config.reactNative,
      )
    : undefined
function run(command: string, args: string[], env = process.env) {
  const result = spawnSync(command, args, { stdio: 'inherit', env })
  if (result.error) throw result.error
  if (result.status !== 0) process.exit(result.status ?? 1)
}
function runAsync(command: string, args: string[], env = process.env) {
  return new Promise<void>((resolve, reject) => {
    const child = spawn(command, args, { stdio: 'inherit', env })
    child.on('error', reject)
    child.on('exit', (status) => (status === 0 ? resolve() : process.exit(status ?? 1)))
  })
}
const bunCompiler = join(engineRoot, 'bun')
const hostScript = join(output, 'host.js')
if (devURL || runtimeOut) {
  run(bunCompiler, [
    'build',
    join(here, 'globals.ts'),
    '--format=iife',
    '--target=browser',
    ...(runtimeOut ? ['--minify'] : []),
    '--outfile=' + hostScript,
    '--metafile=' + join(output, 'host-metafile.json'),
  ])
}
const nativeGraph = runtimeOut
  ? undefined
  : await bundleCoreApp({
      root: config.projectRoot,
      plugins: [macCoreCompiler(repo, repo), ...config.plugins],
      entry: app?.entry ?? resolve(values.entry ?? join(here, 'entry.ts')),
      routerRoot: app?.routerRoot,
      oneOptions: app?.options,
      output,
      bun: bunCompiler,
      platform: 'macos',
      compiled: !devURL,
    })
const sdk = spawnSync('xcrun', ['--show-sdk-path'], {
  encoding: 'utf8',
}).stdout.trim()
const engineObject = join(engine, 'BunEngine.o')
const artifact = runtimeOut
  ? { runtime: runtimeOut }
  : {
      link: prepareMacOSLink({
        output,
        aot: nativeGraph?.aot,
        bunCompiler,
        engineObject,
        sdkPath: sdk,
        developmentEntry: devURL ? hostScript : undefined,
        keepNames: !release,
      }),
    }
const closureCorePromise = runAsync(
  'bun',
  [join(abi, 'closure/build.ts'), 'native', 'library'],
  {
    ...process.env,
    PEACH_CLOSURE_OUT: coreOutput,
    ...(sanitize ? { PEACH_SANITIZE: sanitize } : {}),
    PEACH_CLOSURE_NO_EXPORTS: '1',
  },
)
if (runtimeOut) await closureCorePromise
const sdkFrameworks =
  nativeGraph?.oneSdkFrameworks ??
  (runtimeOut
    ? [
        ...new Set([
          'AVFAudio',
          'AVFoundation',
          'AppKit',
          'AppTrackingTransparency',
          'CoreFoundation',
          'CoreGraphics',
          'CoreText',
          'DeviceCheck',
          'Dispatch',
          'EventKit',
          'Foundation',
          'IOKit',
          'LocalAuthentication',
          'Network',
          'PDFKit',
          'Speech',
          'UniformTypeIdentifiers',
          'WebKit',
          ...(process.env.PEACH_HOST_RUNTIME_SDK_FRAMEWORKS ?? '')
            .split(',')
            .filter(Boolean),
        ]),
      ]
    : [])
const oneServices = [
  ...new Set([
    ...(nativeGraph?.oneServices ??
      (runtimeOut
        ? [
            'OneAudio',
            'OneCrypto',
            'OneDatabase',
            'OneFileSystem',
            'OneHaptics',
            'OneNativeModules',
            'OneNotifications',
            'OneProtectedStore',
            'OneScreenCapture',
            'OneSecureStore',
            'OneStorage',
          ]
        : [])),
    ...(sdkFrameworks.length || nativeGraph?.simulators ? ['OneSDK'] : []),
  ]),
]
const deferredDeviceSwiftSources = [join(abi, 'apple/PeachLanguageModel.swift')]
const swiftPackages = macSwiftPackageSources(nativeGraph?.swiftPackages ?? [], output)
const hasSwiftPackages = swiftPackages.packages.size > 0
const swiftPM = hasSwiftPackages
  ? await buildAppleSwiftPMDependencies({
      appRoot: config.projectRoot,
      swiftPackages: nativeGraph?.swiftPackages ?? [],
      platform: 'macos',
      sdkPath: sdk,
      target: 'arm64-apple-macos' + deploymentTarget,
      jobs: nativeBuildJobs(),
    })
  : undefined
const swiftPMDylib = swiftPM
  ? buildMacSwiftPMDepsDylib({
      output,
      sdk,
      deploymentTarget,
      deps: swiftPM,
    })
  : undefined
const swiftPMLinkFlags = [
  ...(swiftPMDylib ? [swiftPMDylib] : []),
  ...(swiftPM?.linkFlags ?? []),
]
// a runtime slice carries the package host so installed apps build their packages
const swiftPackageHost = hasSwiftPackages || runtimeOut !== undefined
const swiftInputs = hasSwiftPackages ? config.macOSSwift : undefined
const splitSwiftPackages =
  runtimeOut !== undefined || (hasSwiftPackages && !swiftInputs?.sources.length)
const swiftPackageKit = join(output, 'swift-package-kit')
const lazySwiftSources = [
  ...deferredDeviceSwiftSources,
  join(controls, 'OneMacControls.swift'),
  join(controls, 'OneMacToggle.swift'),
  join(oneNativeSources.apple, 'ios/OneNativeControlled.swift'),
  ...(swiftPackageHost ? macSwiftPackageHostSources : []),
  ...(splitSwiftPackages
    ? []
    : [...(swiftInputs?.sources ?? []), ...[...swiftPackages.packages.values()].flat()]),
]
const macServicesPromise = buildMacOneServices({
  repo,
  output,
  services: oneServices,
  sdkPath: sdk,
  deploymentTarget,
  run: runAsync,
  sdkFrameworks,
  sdkSelection: nativeGraph?.oneSdkSelection,
  separateSdkBindings: runtimeOut !== undefined,
  excludeSwiftServices: [
    ...(swiftPackageHost ? ['OneNativeModules'] : []),
    // only Peach.app's window shows these; a Mac app has its own Browser and ImagePicker
    'OneBrowser',
    'OneImagePicker',
  ],
  simulators: nativeGraph?.simulators,
})
if (runtimeOut) await macServicesPromise
const runtimeSdk = runtimeOut
  ? {
      ...(await oneRuntimeSdkBindings(
        {
          sdk: 'macosx',
          sdkPath: sdk,
          target: 'arm64-apple-macos' + deploymentTarget,
          optimizeSwift: true,
          debugLines: false,
          run: runAsync,
        },
        nativeBuildJobs(),
        sdkFrameworks,
        output,
        'macos',
      )),
      sdkFacades: await macRuntimeFacades(output),
    }
  : undefined
const linksMarkdown = runtimeOut !== undefined || nativeGraph?.markdown === true
const markdown = join(output, 'markdown')
const markdownPromise = linksMarkdown
  ? runAsync('bun', [join(abi, 'markdown/build.ts'), 'native', markdown])
  : Promise.resolve()
if (runtimeOut) await markdownPromise
const lazySwiftDylib = buildMacSwiftPackageDylib({
  deploymentTarget,
  output,
  sdk,
  sources: lazySwiftSources,
  controlHeaders: [
    join(controls, 'OneMacosToggleHosting.h'),
    join(controls, 'OneMacosControlsHosting.h'),
  ],
  hasAppPackages: swiftPackageHost,
  emitModule: splitSwiftPackages ? swiftPackageKit : undefined,
  ...(splitSwiftPackages
    ? {}
    : {
        swiftFlags: [
          ...macOSSwiftFlags(swiftInputs).swiftFlags,
          ...(swiftPM?.swiftFlags ?? []),
        ],
        linkFlags: [...macOSSwiftFlags(swiftInputs).linkFlags, ...swiftPMLinkFlags],
      }),
  debug: Boolean(devURL),
})
const packageInputs = macOSSwiftFlags(swiftInputs)
const appSwiftDylibs = splitSwiftPackages
  ? [...swiftPackages.packages].map(([packageId, sources]) =>
      buildMacSwiftPackageDylib({
        deploymentTarget,
        output,
        sdk,
        name: 'OneSwiftPackage_' + packageId,
        sources,
        support: { library: lazySwiftDylib, modules: swiftPackageKit },
        hasAppPackages: false,
        linkFlags: [...packageInputs.linkFlags, ...swiftPMLinkFlags],
        swiftFlags: [
          ...packageInputs.swiftFlags,
          ...(swiftPM?.swiftFlags ?? []),
          ...swiftPackages.flags.get(packageId)!,
        ],
        debug: Boolean(devURL),
      }),
    )
  : []
const includes = [
  here,
  output,
  join(coreOutput, 'native'),
  controls,
  skia,
  join(skia, 'third_party/externals/dawn/include'),
  join(libraries, 'gen/third_party/dawn/include'),
]
const nativeModules = app !== undefined || (nativeGraph?.nativeModules ?? true)
const modules = nativeModules
  ? macModuleInputs(repo, nativeGraph?.nativeSQLite ?? false)
  : null
const [, macServices] = await Promise.all([closureCorePromise, macServicesPromise])
const nitroPackages = appleNitroModules(
  config.projectRoot,
  app?.options.nativeCompiler,
  nativeGraph?.nitroPackages ?? [],
)
if (runtimeOut || nitroPackages.size) stageMacNitroHeaders(repo, output, swiftPackageKit)
const nitroInputsPromise = compileMacNitroPackages(
  nitroPackages,
  config.projectRoot,
  output,
  swiftPackageKit,
  sdk,
  deploymentTarget,
)
if (runtimeOut) await nitroInputsPromise
const objects = [...macServices.objects]
const linksDrawing = Boolean(runtimeOut || devURL || nativeGraph?.drawing)
const linksWeb =
  Boolean(devURL) ||
  !nativeGraph?.oneLinkSet ||
  nativeGraph.oneLinkSet.groups.includes('web')
const linksVideo =
  !nativeGraph?.oneLinkSet || nativeGraph.oneLinkSet.groups.includes('video')
const linksWebGPU =
  Boolean(devURL || linksDrawing) || nativeGraph?.oneLinkSet?.webgpu !== false
const drawingSource = linksDrawing
  ? join(nativePackageRoot(repo, 'react-native-skia'), 'cpp')
  : undefined
if (linksMarkdown) objects.push(join(markdown, 'libpeachmarkdown.a'))
const hostSources = [
  values.main,
  join(here, 'PeachMacSwiftLoad.mm'),
  join(here, 'PeachMacPresentation.mm'),
  join(abi, 'apple/PeachLanguageModel.mm'),
  join(abi, 'apple/PeachPasskeys.mm'),
  join(abi, 'apple/PeachUpdates.mm'),
  join(here, 'PeachMacDevLoader.mm'),
  join(here, 'PeachMacWindowHold.mm'),
  join(here, 'PeachMacText.mm'),
  join(here, 'PeachMacTextInput.mm'),
  join(controls, 'OneMacosTextInputHosting.mm'),
  join(here, 'PeachMacImage.mm'),
  join(here, 'PeachMacSafeArea.mm'),
  join(here, 'PeachMacNavigation.mm'),
  join(here, 'PeachMacSplit.mm'),
  ...(linksVideo ? [join(abi, 'ios/PeachVideo.mm')] : []),
  join(abi, 'ios/PeachCommit.mm'),
  ...(linksMarkdown
    ? [join(abi, 'markdown/host-markdown.cpp'), join(abi, 'ios/PeachMarkdown.mm')]
    : []),
  join(abi, 'vector/PeachVector.mm'),
  ...macServices.nitroSources,
  ...macServices.swiftSources,
  ...(swiftPackageHost
    ? [
        join(here, 'PeachMacSwiftCommands.mm'),
        join(
          oneNativeSources.apple,
          'nitrogen/generated/shared/c++/HybridOneNativeModulesSpec.cpp',
        ),
      ]
    : []),
  ...macServices.runtimeSources,
  join(abi, 'native/PeachSafeArea.mm'),
  join(abi, 'native/PeachHostLoop.cpp'),
  ...(nativeGraph?.simulators
    ? [
        join(abi, 'peach/macos/hosted/hosted_channel.mm'),
        join(abi, 'peach/macos/workspace/PeachSimulators.mm'),
      ]
    : []),
  // the menu bar binds command shortcuts in every app (host.mm)
  join(here, 'OneMacosAppCommands.mm'),
  ...(modules ? [join(here, 'PeachMacModules.mm')] : []),
  ...(modules?.sources ?? []),
]
const webGPUHostSources = [
  join(here, 'PeachMacMount.mm'),
  join(here, 'PeachMacRuntime.mm'),
]
const webGPUUnits = [
  ...webGPUHostSources,
  join(here, 'PeachMacGPU.mm'),
  join(abi, 'gpu/dawn_platform.cpp'),
  join(abi, 'gpu/webgpu_jsc.mm'),
  ...(drawingSource
    ? [
        join(abi, 'apple/PeachDrawing.mm'),
        join(abi, 'apple/PeachDrawingAPI.mm'),
        ...drawingBindingSources.map((name) => join(drawingSource, name)),
      ]
    : []),
].map((source) => ({
  source,
  flags: ['-DPEACH_NATIVE_WEBGPU=1', '-DPEACH_NATIVE_DRAWING=' + Number(linksDrawing)],
}))
const plainUnits = webGPUHostSources.map((source) => ({
  source,
  flags: ['-DPEACH_NATIVE_DRAWING=0'],
}))
const webViewUnits = [join(abi, 'ios/PeachWebView.mm')].map((source) => ({
  source,
  flags: [],
}))
const hostUnit = (
  { source, flags }: { source: string; flags: string[] },
  index: number,
) => ({ source, flags, object: join(output, 'host-' + index + '.o') })
// an installed runtime carries both hosts, and each app links the one its graph needs
const hostUnits = [
  ...hostSources.map((source) => ({ source, flags: [] })),
  ...(runtimeOut || linksWebGPU ? webGPUUnits : []),
  ...(runtimeOut || !linksWebGPU ? plainUnits : []),
  ...(runtimeOut || linksWeb ? webViewUnits : []),
].map(hostUnit)
const hostObjects = hostUnits.slice(0, hostSources.length).map(({ object }) => object)
const selectedObjects = hostUnits.slice(hostSources.length).map(({ object }) => object)
const webViewObjects = selectedObjects.slice(
  (runtimeOut || linksWebGPU ? webGPUUnits.length : 0) +
    (runtimeOut || !linksWebGPU ? plainUnits.length : 0),
)
const swiftServiceSourceSet = new Set(macServices.swiftSources)
const clangVersion = spawnSync('xcrun', ['clang++', '--version'], { encoding: 'utf8' })
if (clangVersion.status !== 0)
  throw new Error(clangVersion.stderr || 'could not identify clang++')
const realRepo = realpathSync(repo)
const realOutput = realpathSync(output)
const portablePrefixes: Array<[string, string]> = [
  [skia, '<skia>'],
  [libraries, '<libs>'],
  [engineRoot, '<engine>'],
  [oneNativeSources.apple, '<one-native>'],
]
if (drawingSource) portablePrefixes.push([drawingSource, '<drawing>'])
if (release?.sparkle) portablePrefixes.push([release.sparkle.dir, '<sparkle>'])
const compileHostObject = createObjectCompiler({
  output,
  repo,
  compiler: 'xcrun',
  mode: 'macos-host' + (sanitize ? '-' + sanitize : ''),
  version: JSON.stringify([
    clangVersion.stdout,
    sdk,
    readFileSync(join(sdk, 'SDKSettings.json'), 'utf8'),
  ]),
  portablePrefixes,
  run: runAsync,
})
const prefixMapFlags = [
  `-ffile-prefix-map=${repo}=/src/contrast`,
  ...(realRepo !== repo ? [`-ffile-prefix-map=${realRepo}=/src/contrast`] : []),
  `-ffile-prefix-map=${output}=/build/out`,
  ...(realOutput !== output ? [`-ffile-prefix-map=${realOutput}=/build/out`] : []),
  `-ffile-prefix-map=${homedir()}=/build`,
]
const tailHostFlags = [
  '-DPEACH_APP_NATIVE_MODULES=' + Number(nativeModules),
  '-DPEACH_APP_SWIFT_PACKAGES=' + Number(swiftPackageHost),
  '-DPEACH_NATIVE_MARKDOWN=' + Number(linksMarkdown),
  '-DPEACH_NATIVE_VIDEO=' + Number(linksVideo),
  ...(drawingSource ? ['-I' + drawingSource] : []),
  '-DPEACH_WEBGPU_HOST_LAYERS=1',
  ...(release?.sparkle ? ['-DONE_SPARKLE=1', '-F' + release.sparkle.dir] : []),
  ...(modules?.flags ?? []),
  ...includes.map((path) => '-I' + path),
]
const hostJobs = nativeBuildJobs()
await mapLimit(hostUnits, hostJobs, async ({ source, flags, object }) => {
  await compileHostObject(
    source,
    object,
    ['clang++', '-std=c++20'],
    [
      ...(source.startsWith(abi + '/')
        ? [
            ...cppChecks(Boolean(devURL) || Boolean(sanitize)),
            '-Werror=unguarded-availability-new',
            ...sanitizerCompileFlags(sanitize),
          ]
        : []),
      sanitize ? '-O1' : '-O2',
      '-DNDEBUG',
      '-fobjc-arc',
      ...prefixMapFlags,
      '-mmacosx-version-min=' + deploymentTarget,
      '-iquote' + engineRoot,
      ...(swiftServiceSourceSet.has(source)
        ? macServices.swiftFlags
        : macServices.nitroFlags),
      ...tailHostFlags,
      ...flags,
      // last, so app module flags cannot turn rtti or arc back on: dawn is built without rtti
      ...(source.endsWith('/dawn_platform.cpp') ? ['-fno-rtti', '-fno-objc-arc'] : []),
    ],
  )
})
const [nitroInputs] = await Promise.all([nitroInputsPromise, markdownPromise])
objects.push(...hostObjects, ...(runtimeOut ? [] : selectedObjects))
const icuSources = writeSkiaICUSources(skia, output)
const icuObjects = [join(output, 'skia-icu-blob.o'), join(output, 'skia-icu-udata.o')]
const icuTarget = ['-arch', 'arm64', '-mmacosx-version-min=' + deploymentTarget]
await mapLimit(
  [
    () =>
      runAsync('xcrun', [
        'clang',
        ...icuTarget,
        '-c',
        icuSources.assembly,
        '-o',
        icuObjects[0],
      ]),
    () =>
      compileHostObject(
        icuSources.lookup,
        icuObjects[1],
        ['clang++', '-std=c++20', '-O2', '-DNDEBUG', ...icuTarget, ...prefixMapFlags],
        icuSources.lookupFlags,
      ),
  ],
  hostJobs,
  async (compile) => {
    await compile()
  },
)
objects.push(...icuObjects)
const archives = readdirSync(libraries)
  .filter(
    (name) =>
      /^lib.*\.a$/.test(name) &&
      !/allocator|raw_ptr|skottie|sksg|skresources|skparagraph/.test(name),
  )
  .map((name) => join(libraries, name))
const pathops = join(libraries, 'obj/src/pathops')
const pathObjects = readdirSync(pathops)
  .filter((name) => name.endsWith('.o'))
  .map((name) => join(pathops, name))

const swiftDylibs = [
  ...(swiftInputs?.dynamicLibraries ?? []),
  lazySwiftDylib,
  ...(swiftPMDylib ? [swiftPMDylib] : []),
  ...(swiftPM?.frameworks ?? []),
  ...appSwiftDylibs,
]
const inputs = [
  ...sanitizerLinkFlags(sanitize),
  engineObject,
  ...objects,
  ...macServices.linkFlags,
  ...nitroInputs,
  '-Wl,-rpath,@executable_path/../Frameworks',
  join(coreOutput, 'native/libpeach-core.a'),
  '-framework',
  'Carbon',
  ...(modules?.link ?? []),
  ...archives,
  ...pathObjects,
  ...[
    ...new Set([
      'AppKit',
      ...macServices.frameworks,
      ...(linksVideo ? ['AVFoundation', 'CoreMedia'] : []),
      ...(!runtimeOut && linksWeb ? ['WebKit'] : []),
      'CoreFoundation',
      'CoreGraphics',
      'CoreVideo',
      'ImageIO',
      'CoreText',
      'Foundation',
      'IOSurface',
      'Metal',
      'QuartzCore',
      'IOKit',
      'Security',
    ]),
  ].flatMap((name) => ['-framework', name]),
]
if (artifact.runtime !== undefined) {
  if (!runtimeSdk) throw new Error('A One runtime needs its SDK bindings')
  console.log(
    writeAppleRuntime(artifact.runtime, {
      sdk: 'macosx',
      abi: readCoreABI(join(abi, '../native/core/peach_core.h')),
      deploymentTarget,
      compiler: bunCompiler,
      engineObject,
      hostScript,
      imageTool: compileIOSAppImageTool(join(output, 'prepare-image')),
      inputs,
      services: oneServices,
      sdkFrameworks,
      ...runtimeSdk,
      features: ['nativeModules', 'markdown', 'drawing', 'Swift route roots'],
      compileKit: {
        directory: swiftPackageKit,
        swiftFlags: [],
        nativeFlags: [],
        headers: [],
      },
      swiftPackageLibrary: lazySwiftDylib,
      groupInputs: [
        {
          requires: ['webgpu'],
          inputs: selectedObjects.slice(0, webGPUUnits.length),
          otherwise: selectedObjects.slice(
            webGPUUnits.length,
            webGPUUnits.length + plainUnits.length,
          ),
        },
        {
          requires: ['web'],
          inputs: [...webViewObjects, '-framework', 'WebKit'],
          otherwise: [],
        },
      ],
    }),
  )
} else {
  const icon =
    (app?.options.native ? app.options.native.app?.icon : undefined) ?? config.icon
  // without app.icon the app shows One's icon, which a store listing must not ship
  if (store && !icon) throw new Error('a Mac App Store build requires app.icon')
  const signing = await macSigningEntitlements({
    bundleId: values['bundle-id'],
    appName,
    entitlements: values.entitlements
      ? resolve(values.entitlements)
      : join(here, 'One.entitlements'),
    profile: values['provisioning-profile'],
    store,
    output,
  })
  let extraResources = values.resources
  if (swiftPM?.resources.length) {
    const staged = join(output, 'app-resources')
    rmSync(staged, { recursive: true, force: true })
    mkdirSync(staged, { recursive: true })
    if (values.resources) cpSync(resolve(values.resources), staged, { recursive: true })
    for (const resource of swiftPM.resources)
      cpSync(resolve(resource), join(staged, basename(resource)), { recursive: true })
    extraResources = staged
  }
  const bundle = assembleMacOSApp({
    deploymentTarget,
    output,
    appName,
    displayName: values['display-name'],
    executableName: values['executable-name'],
    bundleId: values['bundle-id'],
    notifications: app?.options.native
      ? app.options.native.app?.notifications
      : undefined,
    audio: app?.options.native ? app.options.native.app?.audio : undefined,
    faceUsage: app?.options.native
      ? app.options.native.app?.ios?.faceIdUsageDescription
      : undefined,
    trackingUsage: app?.options.native
      ? app.options.native.app?.ios?.infoPlist?.NSUserTrackingUsageDescription
      : undefined,
    cameraUsage: app?.options.native
      ? app.options.native.app?.imagePicker?.camera
      : undefined,
    calendar: app?.options.native ? app.options.native.app?.calendar : undefined,
    speech: app?.options.native ? app.options.native.app?.speech : undefined,
    urlSchemes: [
      ...new Set([
        ...(values['url-scheme'] ?? []),
        ...(app?.options.native ? [app.options.native.app?.scheme ?? []].flat() : []),
        ...[app?.options.router?.linking?.scheme ?? []].flat(),
      ]),
    ],
    icon,
    projectRoot: config.projectRoot,
    nativeRoutePackage: app?.nativeRoutePackage,
    category,
    signingIdentity,
    provisioningProfile: signing.profile,
    entitlements: signing.entitlements,
    extraResources,
    nativeAssets: nativeGraph?.nativeAssets,
    devURL,
    link: artifact.link,
    hostScript,
    inputs,
    dylibs: swiftDylibs,
    release,
  })
  console.log(bundle)
  if (release && store && signing.profile)
    distributeMacAppStore(
      bundle,
      appName,
      release,
      signing.profile,
      values['package-only'],
    )
  else if (release && !desktopHelper)
    distributeMacApp(bundle, appName, signingIdentity, release, values['package-only'])
}
