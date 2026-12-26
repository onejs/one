import { existsSync, readdirSync, readFileSync, realpathSync } from 'node:fs'
import { createRequire } from 'node:module'
import { fileURLToPath } from 'node:url'
import { frameworkFile } from '@one/bundler/framework-files'
import { installedPackageRoot } from '@one/bundler/host-paths'
import { basename, dirname, join, modulePath, resolve } from '@one/bundler/host-paths'
import {
  analyzeModule,
  catalogNames,
  emptyUsage,
  groupsForUsage,
  keyPattern,
  mightUseGroups,
  type LinkSetCatalog,
} from '@one/bundler/ios-link-set'
import { parseSync, Visitor, type Node } from '@one/bundler/oxc'
import { nativeAppInput, oneRuntimeInput } from '@one/native-engine/app-input'
import { macSdkFacadeId, sdkFacades } from '../../one-v3/native/apple/sdk/facades'
import { oneReactNativeLibraries } from './hostPackages'
import { readOneServiceSpecs } from './nitroInputs'
import { discoverOneSdkSelectionWithDiagnostics } from './sdkSelection'
import type { NativeAotGraph } from '@one/native-engine/types'

export const oneAppleSourceRoot = modulePath(
  fileURLToPath(new URL('../../one-v3/native/apple/', import.meta.url)),
)
const peachEngineRoot = frameworkFile('packages/peach-engine') + '/'
const oneV3SourceRoot = frameworkFile('packages/one-v3/src') + '/'
const oneRuntimeSourceRoot = frameworkFile('packages/one-runtime/src') + '/'
const gameEntry = nativeAppInput(resolve(oneV3SourceRoot, 'game/index.ts'))
const physicsEntry = nativeAppInput(resolve(oneV3SourceRoot, 'game/physics/index.ts'))
const ktx2Entry = nativeAppInput(
  resolve(oneV3SourceRoot, 'game/scene/ktx2Transcoder.native.ts'),
)
const onePlatformSourceRoot = modulePath(
  fileURLToPath(new URL('../../one-v3/src/platform/', import.meta.url)),
)
export const oneDrawingInput = oneRuntimeInput('drawing/canvas.tsx')
const androidComposeInput = oneRuntimeInput('android/compose-node.tsx')
// UI.Shader, ShaderEffect and skins all draw through this surface
const oneShaderInput = nativeAppInput(resolve(onePlatformSourceRoot, 'ShaderSurface.tsx'))
export const oneNativeSources = {
  apple: oneAppleSourceRoot,
  android: modulePath(
    fileURLToPath(new URL('../../one-v3/native/android/', import.meta.url)),
  ),
  cpp: modulePath(
    fileURLToPath(new URL('../../one-v3/native/shared/cpp/', import.meta.url)),
  ),
  platform: onePlatformSourceRoot,
}
export const oneLinkSetFile = modulePath(
  fileURLToPath(new URL('../../one-v3/src/platform/ios-link-set.json', import.meta.url)),
)
export const oneLinkSet: LinkSetCatalog = JSON.parse(readFileSync(oneLinkSetFile, 'utf8'))
// host dispatch tables name every supported component, used or not
const componentHostTables = new Set([
  nativeAppInput(
    frameworkFile('packages/peach-engine/core-abi/ios/swift-ui-codegen.tsx'),
  ),
  nativeAppInput(
    frameworkFile(
      'packages/peach-engine/core-abi/react-native/native-component-hosts.ts',
    ),
  ),
])
const skinSoundPlayer = resolve(oneV3SourceRoot, 'skin/skinSoundPlayer.ios.ts')

export function oneServices(
  platform = onePlatformSourceRoot,
  apple = oneAppleSourceRoot,
) {
  return readOneServiceSpecs(platform, apple)
}

function nativePackageInput(repo: string, name: string) {
  const searchPaths = createRequire(join(repo, 'package.json')).resolve.paths(name)
  const packagePath = searchPaths
    ?.map((directory) => join(directory, name))
    .find(existsSync)
  const root = packagePath ? modulePath(realpathSync(packagePath)) + '/' : null
  return (path: string) =>
    ('/' + path).includes('/node_modules/' + name + '/') ||
    (root !== null && resolve(repo, path).startsWith(root))
}

export function importsNativePackage(repo: string, inputs: string[], name: string) {
  return inputs.some(nativePackageInput(repo, name))
}

function installedPackageRoots(inputs: readonly string[]) {
  return new Set(inputs.flatMap((input) => installedPackageRoot(input) ?? []))
}

// installed packages with a nitro.json whose JavaScript the app reaches and that
// autolink a hybrid object on the platform; each compiles from its published source
export function discoverNitroPackages(
  inputs: readonly string[],
  platform: 'apple' | 'android',
) {
  const roots = installedPackageRoots(inputs)
  return [...roots]
    .filter((root) => existsSync(join(root, 'nitro.json')))
    .map((root) => modulePath(realpathSync(root)))
    .filter((root) => nitroHybrids(root, platform).length)
    .sort()
}

// the packages an app's javascript reaches whose own native sources a react native
// build compiles: a podspec for apple, an android project for android
export function discoverReactNativeLibraries(
  inputs: readonly string[],
  platform: 'apple' | 'android',
) {
  const roots = installedPackageRoots(inputs)
  return [...roots]
    .filter((root) => {
      if (
        isNitroRoot(root) ||
        /\/node_modules\/(?:react-native|@react-native\/[^/]+)$/.test(root)
      )
        return false
      const manifest: unknown = JSON.parse(
        readFileSync(join(root, 'package.json'), 'utf8'),
      )
      if (typeof manifest !== 'object' || manifest === null) return false
      const name = 'name' in manifest ? manifest.name : undefined
      if (typeof name !== 'string' || oneReactNativeLibraries.has(name)) return false
      // view libraries need a Fabric host, which One does not have
      const codegen = 'codegenConfig' in manifest ? manifest.codegenConfig : undefined
      if (
        typeof codegen === 'object' &&
        codegen !== null &&
        'type' in codegen &&
        codegen.type !== 'modules'
      )
        return false
      return platform === 'apple'
        ? readdirSync(root).some((file) => file.endsWith('.podspec')) &&
            !['ios', 'apple'].some(
              (folder) =>
                existsSync(join(root, folder)) &&
                readdirSync(join(root, folder), {
                  recursive: true,
                  encoding: 'utf8',
                }).some((file) => file.endsWith('.swift')),
            )
        : existsSync(join(root, 'android/build.gradle')) ||
            existsSync(join(root, 'android/build.gradle.kts'))
    })
    .map((root) => modulePath(realpathSync(root)))
    .sort()
}

const nitroRoots = new Map<string, boolean>()

// Nitro's core or a Nitro package: their JavaScript reads a few react-native members
function isNitroRoot(root: string) {
  let nitro = nitroRoots.get(root)
  if (nitro === undefined)
    nitroRoots.set(
      root,
      (nitro =
        basename(root) === 'react-native-nitro-modules' ||
        existsSync(join(root, 'nitro.json'))),
    )
  return nitro
}

export function isNitroPackageFile(file: string) {
  const root = installedPackageRoot(file)
  return root !== undefined && isNitroRoot(root)
}

const nitroPlatformKey = { apple: 'ios', android: 'android' } as const

export function nitroHybrids(root: string, platform: 'apple' | 'android') {
  const manifest = join(root, 'nitro.json')
  const config: unknown = JSON.parse(readFileSync(manifest, 'utf8'))
  if (!config || typeof config !== 'object')
    throw new Error('invalid Nitro manifest ' + manifest)
  const entries =
    'autolinking' in config &&
    config.autolinking &&
    typeof config.autolinking === 'object'
      ? Object.entries(config.autolinking)
      : []
  return entries.flatMap(([name, entry]: [string, unknown]) => {
    if (!entry || typeof entry !== 'object') return []
    // nitrogen before 0.33 names the implementation per language
    const legacy = 'cpp' in entry ? 'c++' : platform === 'apple' ? 'swift' : 'kotlin'
    if ('cpp' in entry || 'swift' in entry || 'kotlin' in entry)
      return legacy === 'c++' || legacy in entry ? [{ name, language: legacy }] : []
    const target =
      nitroPlatformKey[platform] in entry
        ? Reflect.get(entry, nitroPlatformKey[platform])
        : 'all' in entry
          ? entry.all
          : undefined
    const language =
      target && typeof target === 'object' && 'language' in target
        ? target.language
        : undefined
    if (target === undefined) return []
    if (language !== 'c++' && language !== 'swift' && language !== 'kotlin')
      throw new Error(`${manifest} autolinks ${name} in an unknown language`)
    return [{ name, language }]
  })
}

// the Nitro core a runtime links, from the headers it ships
export function linkedNitroVersion(includes: string) {
  const file = join(includes, 'NitroModules/NitroDefines.hpp')
  const version = /#define NITRO_VERSION "([^"]+)"/.exec(readFileSync(file, 'utf8'))?.[1]
  if (!version) throw new Error('no NITRO_VERSION in ' + file)
  return version
}

const nitroGeneratorFloor = [0, 35] as const

// nitrogen writes code against one Nitro core; a package generated by a nitrogen
// newer than the linked core, or older than the 0.35 ABI, cannot link with it
export function requireNitroGenerator(root: string, nitroVersion: string) {
  const manifest: unknown = JSON.parse(readFileSync(join(root, 'package.json'), 'utf8'))
  const field = (key: string) =>
    manifest && typeof manifest === 'object' && key in manifest
      ? Reflect.get(manifest, key)
      : undefined
  const name = String(field('name') ?? root)
  const development = field('devDependencies')
  const declared = ['nitrogen', 'react-native-nitro-modules']
    .map((key) =>
      development && typeof development === 'object' ? Reflect.get(development, key) : '',
    )
    .find((range) => typeof range === 'string' && /\d+\.\d+/.test(range))
  const generator = typeof declared === 'string' && /(\d+)\.(\d+)/.exec(declared)
  const [major = 0, minor = 0] = nitroVersion.split('.').map(Number)
  const compatible =
    generator &&
    Number(generator[1]) === major &&
    Number(generator[2]) <= minor &&
    (major > nitroGeneratorFloor[0] || Number(generator[2]) >= nitroGeneratorFloor[1])
  if (!compatible)
    throw new Error(
      `${name} ${String(field('version'))} was generated by nitrogen ${declared || '(undeclared)'}; this One release links Nitro ${nitroVersion} and compiles packages generated by nitrogen ${nitroGeneratorFloor.join('.')} through ${major}.${minor}`,
    )
}

export function discoverOneServices(
  repo: string,
  inputs: string[],
  installed?: readonly string[],
  useSourceSelection = false,
) {
  const namespace = resolve(oneV3SourceRoot, 'platform/namespace.ios.ts')
  if (
    inputs.includes(namespace) ||
    (!useSourceSelection && inputs.some(nativePackageInput(repo, 'one')))
  )
    return installed
      ? [...installed]
      : oneServices()
          .map(({ name }) => name)
          .sort()
  return [
    ['platform/sdk/iosRuntime.native.ts', 'OneSDK'],
    ['platform/sdk/iosRuntime.ui.ios.ts', 'OneSDK'],
    ['keyboard/bindings.native.ts', 'OneKeyboard'],
    ['platform/adaptive/index.native.ts', 'OneAdaptive'],
    ['platform/adaptive/metrics.native.ts', 'OneAdaptive'],
    ['platform/app-intents/index.native.ts', 'OneAppIntents'],
    ['platform/audio/hybrid.ts', 'OneAudio'],
    ['platform/audio/hybrid.native.ts', 'OneAudio'],
    ['platform/audio/hybrid.macos.ts', 'OneAudio'],
    ['platform/auth/index.native.ts', 'OneAppleAuth'],
    ['platform/background-tasks/index.native.ts', 'OneBackgroundTasks'],
    ['platform/barometer/index.native.ts', 'OneBarometer'],
    ['platform/browser/index.native.ts', 'OneBrowser'],
    ['platform/contacts/backend.ts', 'OneContacts'],
    ['platform/contact-ui/index.native.ts', 'NativeCNContact'],
    ['platform/contact-ui/index.native.ts', 'NativeCNContactStore'],
    ['platform/contact-ui/index.native.ts', 'OneContactUI'],
    ['platform/crypto/index.native.ts', 'OneCrypto'],
    ['platform/crypto/index.plain.ios.ts', 'OneCrypto'],
    ['platform/data-scanner/index.native.ts', 'OneDataScanner'],
    ['platform/native-source/index.native.ts', 'OneNativeModules'],
    ['platform/storage/index.native.ts', 'OneStorage'],
    ['platform/storage/index.plain.ios.ts', 'OneStorage'],
    ['platform/file-system/index.plain.ios.ts', 'OneFileSystem'],
    ['platform/database/database.native.ts', 'OneDatabase'],
    ['platform/file-system/hybrid.native.ts', 'OneFileSystem'],
    ['platform/haptics/index.native.ts', 'OneHaptics'],
    ['platform/haptics/index.plain.ios.ts', 'OneHaptics'],
    ['platform/image-manipulator/index.native.ts', 'OneImageManipulator'],
    ['platform/image-picker/index.native.ts', 'OneImagePicker'],
    ['platform/image-picker/index.plain.ios.ts', 'OneImagePicker'],
    ['platform/launchScreen/index.native.ts', 'OneLaunchScreen'],
    ['platform/location/index.native.ts', 'OneLocation'],
    ['platform/map-services/index.native.ts', 'OneMapServices'],
    ['platform/message-ui/index.native.ts', 'OneMailCompose'],
    ['platform/message-ui/index.native.ts', 'OneMessageCompose'],
    ['platform/motion/index.native.ts', 'OneMotion'],
    ['platform/notifications/index.native.ts', 'OneNotifications'],
    ['platform/pedometer/index.native.ts', 'OnePedometer'],
    ['platform/photo-library/index.native.ts', 'OnePhotoLibrary'],
    ['platform/protected-store/index.native.ts', 'OneProtectedStore'],
    ['platform/purchases/index.native.ts', 'OnePurchases'],
    ['platform/quick-actions/index.native.ts', 'OneQuickActions'],
    ['platform/screen-capture/index.native.ts', 'OneScreenCapture'],
    ['platform/screen-capture/index.macos.ts', 'OneScreenCapture'],
    ['platform/screen-orientation/index.native.ts', 'OneScreenOrientation'],
    ['platform/secure-store/index.native.ts', 'OneSecureStore'],
    ['platform/secure-store/index.plain.ios.ts', 'OneSecureStore'],
    ['platform/share-target/index.plain.ios.ts', 'OneShareTarget'],
    ['platform/speech/index.native.ts', 'OneSpeech'],
    ['platform/speech-synthesis/index.native.ts', 'OneSpeechSynthesis'],
    ['platform/store-review/index.native.ts', 'OneStoreReview'],
    ['platform/updates/index.native.ts', 'OneUpdates'],
    ['platform/updates/index.plain.ios.ts', 'OneUpdates'],
    ['platform/vision-kit/index.native.ts', 'OneDocumentCamera'],
  ].flatMap(([file, service]) =>
    inputs.includes(resolve(oneV3SourceRoot, file)) ? [service] : [],
  )
}

function oneSdkFramework(input: string) {
  if (input.startsWith('one-virtual:'))
    return macSdkFacadeId.exec(input.slice('one-virtual:'.length))?.[1]
  const path = resolve(input)
  if (path.startsWith(sdkFacades))
    return /^(\w+)(?:\/|\.mjs$)/.exec(path.slice(sdkFacades.length))?.[1]
}

export function discoverOneSdkFrameworks(inputs: string[]) {
  return [...new Set(inputs.flatMap((input) => oneSdkFramework(input) ?? []))].sort()
}

export function discoverOneSdkSelection(modules: NativeAotGraph['modules']) {
  return discoverOneSdkSelectionWithDiagnostics(modules).selection
}

function mayRequestGPUContext({
  id,
  contents,
  loader,
}: NativeAotGraph['modules'][number]) {
  if (loader === 'json' || !contents.includes('getContext')) return false
  const parsed = parseSync(id, contents, {
    lang: loader === 'js' ? 'jsx' : loader,
    sourceType: 'unambiguous',
    preserveParens: false,
  })
  if (parsed.errors.length) return true
  // a getter passed elsewhere or called with a dynamic kind can still request webgpu.
  const nonGPUCalls = new Set<Node>()
  const literal = (node: Node) => {
    if (node.type === 'Literal') return String(node.value)
    if (node.type === 'TemplateLiteral' && !node.expressions.length)
      return node.quasis[0]?.value.cooked
  }
  const namesContext = (key: Node, computed: boolean) =>
    (!computed && key.type === 'Identifier' && key.name === 'getContext') ||
    literal(key) === 'getContext'
  let possible = false
  new Visitor({
    CallExpression({ callee, arguments: [kind] }) {
      if (
        callee.type !== 'MemberExpression' ||
        !namesContext(callee.property, callee.computed)
      )
        return
      const context = kind && literal(kind)
      if (!kind || (context !== undefined && context !== 'webgpu'))
        nonGPUCalls.add(callee)
    },
    MemberExpression(node) {
      if (namesContext(node.property, node.computed) && !nonGPUCalls.has(node))
        possible = true
    },
    ObjectPattern({ properties }) {
      if (
        properties.some(
          (prop) => prop.type === 'Property' && namesContext(prop.key, prop.computed),
        )
      )
        possible = true
    },
  }).visit(parsed.program)
  return possible
}

// Android links Play Billing and Play Review independently of Apple's StoreKit controls.
export const androidLinkSet: LinkSetCatalog = {
  groups: {
    ...oneLinkSet.groups,
    store: {
      frameworks: [],
      components: [],
      hybrids: ['OnePurchases'],
      uses: ['Purchases'],
    },
    storeReview: {
      frameworks: [],
      components: [],
      hybrids: ['OneStoreReview'],
      uses: ['StoreReview'],
    },
  },
}

export function discoverOneLinkSet(
  repo: string,
  modules: NativeAotGraph['modules'],
  sdkFrameworks: readonly string[],
  needsWeb: boolean,
  catalog = oneLinkSet,
) {
  const legacyOneInput = nativePackageInput(repo, 'one')
  const keys = new Set(catalogNames(catalog).keys.keys())
  const pattern = keyPattern(keys)
  const usage = emptyUsage()
  const isGameEntry = (specifier: string, target?: string) =>
    specifier === 'one/game' || target === gameEntry
  for (const { id, contents, dependencies } of modules) {
    if (
      legacyOneInput(id) ||
      id.startsWith(onePlatformSourceRoot) ||
      id.startsWith(sdkFacades) ||
      componentHostTables.has(id)
    )
      continue
    // static One reads become absolute imports during compilation.
    const resolvesToPlatformSource = (specifier: string) =>
      specifier.startsWith(onePlatformSourceRoot) &&
      dependencies[specifier]?.startsWith(onePlatformSourceRoot) === true
    if (
      mightUseGroups(contents, keys, pattern) ||
      Object.keys(dependencies).some(resolvesToPlatformSource)
    )
      analyzeModule(
        contents,
        id,
        keys,
        usage,
        (specifier) =>
          isGameEntry(specifier, dependencies[specifier]) ||
          dependencies[specifier]?.startsWith(sdkFacades) === true,
        resolvesToPlatformSource,
      )
    if (usage.all) break
  }
  const groups = new Set(groupsForUsage(usage, catalog))
  const gameAudio = modules.some(({ id, contents, dependencies }) => {
    const isGame = (specifier: string) => isGameEntry(specifier, dependencies[specifier])
    if (!Object.keys(dependencies).some(isGame)) return false
    const game = emptyUsage()
    analyzeModule(
      contents,
      id,
      new Set(),
      game,
      (specifier) => !isGame(specifier),
      isGame,
    )
    return game.all || game.names.has('Audio')
  })
  const isFrameworkInternal = (id: string) => {
    return (
      legacyOneInput(id) ||
      id.endsWith('.d.ts') ||
      id.startsWith(peachEngineRoot) ||
      id.startsWith(oneV3SourceRoot) ||
      id.startsWith(oneRuntimeSourceRoot) ||
      id.startsWith(sdkFacades) ||
      componentHostTables.has(id) ||
      id.includes('/packages/one-bundler/') ||
      id.includes('/packages/peachsim/') ||
      id.includes('/packages/peach-compat/') ||
      id.includes('/packages/peach-globals/') ||
      id.includes('/packages/peach-kit/') ||
      id.includes('/node_modules/css-tree/')
    )
  }
  const webViewHost = oneRuntimeInput('ios/webview-host.ts')
  const nativeWebView = nativeAppInput(
    frameworkFile('packages/peach-engine/core-abi/ios/native-webview.tsx'),
  )
  const webViewUsed =
    needsWeb ||
    modules.some(({ id, contents, dependencies }) => {
      if (componentHostTables.has(id) || id === nativeWebView) return false
      const targets = Object.values(dependencies)
      return (
        targets.includes(webViewHost) ||
        targets.includes(nativeWebView) ||
        /\bRNCWebView\b/.test(contents) ||
        (!isFrameworkInternal(id) &&
          /<iframe\b|createElement\(\s*['"]iframe['"]\s*\)|\bHTMLIFrameElement\b/.test(
            contents,
          ))
      )
    })
  if (webViewUsed) groups.add('web')
  const videoUsed =
    usage.all ||
    modules.some(({ id, contents }) => {
      if (isFrameworkInternal(id)) return false
      return /<video\b|createElement\(\s*['"]video['"]\s*\)|\bHTMLVideoElement\b/.test(
        contents,
      )
    })
  if (videoUsed) groups.add('video')
  if (catalog === androidLinkSet && modules.some(({ id }) => id === androidComposeInput))
    groups.add('compose')
  const webgpuUsed =
    usage.all ||
    modules.some((module) => {
      // drawing renders through the same gpu host as shaders
      if (module.id === oneShaderInput || module.id === oneDrawingInput) return true
      const { id, contents } = module
      if (isFrameworkInternal(id)) return false
      // without the gpu a css blend mode rasters the whole viewport on the cpu every frame
      return (
        /\b(?:navigator\.gpu|GPUShaderModule|GPUBuffer|WebGPURenderer|typegpu|skinRipple|WorldPlayer|startWorldRenderer|createWorld|peachGpu|peachShader|mixBlendMode)\b|mix-blend-mode|['"]use gpu['"]|['"]one\/game(?:\/[^'"]*)?['"]|<canvas\b|createElement\(\s*['"]canvas['"]\s*\)/.test(
          contents,
        ) || mayRequestGPUContext(module)
      )
    })
  const runtimeCssCompiler =
    usage.all ||
    modules.some(({ id, contents }) => {
      // one's own ui finds elements by selector while running, so it counts like app code
      if (isFrameworkInternal(id) && !id.startsWith(oneV3SourceRoot)) return false
      return (
        /\b(?:querySelector|querySelectorAll|insertRule|deleteRule|styleSheets|defineBreakpoints|createStyle)\b|\bstyle\s*\(|\.(?:matches|closest|animate)\s*\(|<style\b|createElement\(\s*['"]style['"]\s*\)|\bmatchMedia\s*\(|registerNativeStylesheet\s*\(\s*(?:"(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*')\s*,\s*(?:"(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*')\s*,\s*['"]css['"]/.test(
          contents,
        ) ||
        (/\b(?:compiledStyle|compiledStyleComposition)\b/.test(contents) &&
          !/\bregisterNativeRuleBuckets\b/.test(contents))
      )
    })
  const devMenu =
    usage.all ||
    modules.some(({ id, contents }) => {
      if (isFrameworkInternal(id)) return false
      return /\bconfigureDevMenu\b/.test(contents)
    })
  if (modules.some(({ id }) => id === skinSoundPlayer)) groups.add('media')
  const services = new Set<string>()
  const optionalServices = new Set<string>()
  for (const [group, { frameworks, hybrids }] of Object.entries(catalog.groups)) {
    if (frameworks.some((framework) => sdkFrameworks.includes(framework)))
      groups.add(group)
    for (const hybrid of hybrids) {
      optionalServices.add(hybrid)
      if (groups.has(group)) services.add(hybrid)
    }
  }
  const photos = catalog.groups.photos
  if (!photos) throw new Error('missing One photos link group')
  return {
    groups: [...groups].sort(),
    drawing: modules.some(({ id }) => id === oneDrawingInput),
    physics: modules.some(({ id }) => id === physicsEntry),
    ktx2: modules.some(({ id }) => id === ktx2Entry),
    webgpu: webgpuUsed,
    gameAudio,
    runtimeCssCompiler,
    devMenu,
    omittedServices: optionalServices.difference(services),
    usesPhotoControls:
      usage.all ||
      photos.frameworks.some((name) => sdkFrameworks.includes(name)) ||
      photos.components.some(
        (name) => usage.keys.has(name) || usage.names.has(name.replace(/^OneNative/, '')),
      ) ||
      [
        ...(photos.modifiers ?? []),
        ...(photos.slots ?? []),
        ...(photos.values ?? []),
      ].some((name) => usage.keys.has(name)),
  }
}

export function androidHostOmissions(linkSet?: ReturnType<typeof discoverOneLinkSet>) {
  const omitted = new Set(linkSet?.omittedServices)
  if (!linkSet) return omitted
  for (const group of ['media', 'video', 'compose'])
    if (!linkSet.groups.includes(group)) omitted.add(group)
  return omitted
}

export function iosAppLinkSet(
  graph: {
    oneServices: readonly string[]
    oneSdkFrameworks: readonly string[]
    oneLinkSet?: ReturnType<typeof discoverOneLinkSet>
  },
  {
    plainIOS,
    compiled,
    customHost = false,
    nativeExtensions = false,
    headlessServices = [],
  }: {
    plainIOS: boolean
    compiled: boolean
    customHost?: boolean
    nativeExtensions?: boolean
    headlessServices?: readonly string[]
  },
) {
  const linkSet = customHost ? undefined : graph.oneLinkSet
  const groups = linkSet?.groups
  const deferPhotoServices =
    compiled &&
    plainIOS &&
    groups?.includes('photos') === true &&
    linkSet?.usesPhotoControls === false
  return {
    groups,
    omittedServices: linkSet && [...linkSet.omittedServices],
    services: [
      ...new Set([
        ...graph.oneServices.filter((name) => !linkSet?.omittedServices.has(name)),
        ...headlessServices,
        'OneUpdates',
      ]),
    ],
    linksWeb: !groups || groups.includes('web'),
    linksLanguageModel: !groups || groups.includes('languageModel'),
    linksWebGPU: !linkSet || linkSet.webgpu,
    linksPhysics: !linkSet || linkSet.physics,
    linksKtx2: !linkSet || linkSet.ktx2,
    linksGameAudio: !linkSet || linkSet.gameAudio,
    linksVideo: !groups || groups.includes('video'),
    linksMedia: !groups || groups.includes('media'),
    linksRuntimeCss: !linkSet || linkSet.runtimeCssCompiler,
    linksDevMenu: !compiled || !linkSet || linkSet.devMenu,
    deferAppleSignIn: compiled && plainIOS && groups?.includes('account') === true,
    deferPhotoServices,
    deferSwiftUI:
      compiled &&
      plainIOS &&
      !nativeExtensions &&
      !graph.oneSdkFrameworks.some(
        (framework) => framework === 'SwiftUI' || framework === 'SwiftUICore',
      ) &&
      groups !== undefined,
  }
}

export function oneService(name: string, platform: string, apple?: string) {
  const service = oneServices(platform, apple).find((service) => service.name === name)
  if (!service) throw new Error('no Apple Nitro implementation for ' + name)
  return service
}
