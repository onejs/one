import { execFile, execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  copyFileSync,
  cpSync,
  existsSync,
  lstatSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  readlinkSync,
  realpathSync,
  renameSync,
  rmSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { basename, dirname, join, relative, resolve } from 'node:path'
import { promisify } from 'node:util'
import { frameworkFile } from '@one/bundler/framework-files'
import {
  swiftPackageCompileFlags,
  writeSwiftPackageArtifacts,
} from '@one/bundler/native-source-contract'
import { swiftPackageId } from '@one/bundler/swift-package-id'
import { embeddedUpdate } from '../../updates/embeddedUpdate'
import { defaultIOSPurposeStrings } from './iosPurposeStrings'
import type { OneNativeApp } from '@one/bundler/project-options'
import type { NativeAppManifest } from 'one/native'

type PlistValue = string | number | boolean | Date | PlistValue[] | Plist
type Plist = { [key: string]: PlistValue }

const portrait = [
  'UIInterfaceOrientationPortrait',
  'UIInterfaceOrientationPortraitUpsideDown',
]
const landscape = [
  'UIInterfaceOrientationLandscapeLeft',
  'UIInterfaceOrientationLandscapeRight',
]
const widgetsDirectory = frameworkFile('packages/one-v3/native/ios-widgets/')
const shareTargetDirectory = frameworkFile(
  'packages/one-v3/native/apple/ios/ShareTarget/',
)

function appIconPreviewName(name?: string) {
  return `AppIconPreview${name ?? 'Primary'}`
}

export const DEFAULT_LAUNCH_SCREEN_WIDTH = 200

export function iosLaunchScreenConfig(splash?: NonNullable<NativeAppManifest['splash']>) {
  if (!splash) return null
  return {
    width: splash.width ?? DEFAULT_LAUNCH_SCREEN_WIDTH,
    cover: splash.resizeMode === 'cover',
    backgroundImage: Boolean(splash.backgroundImage),
    backgroundColor: splash.backgroundColor,
    darkBackgroundColor: splash.dark?.backgroundColor ?? splash.backgroundColor,
  }
}

export function iosAppIconPreviews(app?: NativeAppManifest) {
  if (!app?.icon || !app.alternateIcons) return
  return [undefined, ...Object.keys(app.alternateIcons)].map((name) => ({
    name,
    ios: appIconPreviewName(name),
  }))
}

function xml(text: string): string {
  return text.replaceAll('&', '&amp;').replaceAll('<', '&lt;').replaceAll('>', '&gt;')
}

function plistNode(value: PlistValue, productName?: string): string {
  if (typeof value === 'string') {
    const text = productName ? value.replaceAll('$(PRODUCT_NAME)', productName) : value
    return `<string>${xml(text)}</string>`
  }
  if (typeof value === 'boolean') return value ? '<true/>' : '<false/>'
  if (typeof value === 'number') {
    const tag = Number.isInteger(value) ? 'integer' : 'real'
    return `<${tag}>${value}</${tag}>`
  }
  if (value instanceof Date)
    return `<date>${value.toISOString().replace(/\.\d{3}Z$/, 'Z')}</date>`
  if (Array.isArray(value))
    return `<array>${value.map((child) => plistNode(child, productName)).join('')}</array>`
  return `<dict>${Object.entries(value)
    .map(([key, child]) => `<key>${xml(key)}</key>${plistNode(child, productName)}`)
    .join('')}</dict>`
}

export function writePlist(path: string, value: Plist, productName?: string) {
  const contents = `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
${plistNode(value, productName)}
</plist>
`
  writeText(path, contents)
}

function writeText(path: string, contents: string) {
  if (!existsSync(path) || readFileSync(path, 'utf8') !== contents) {
    writeFileSync(path, contents)
  }
}

export function simulatorEntitlementLinkFlags(
  output: string,
  bundleId: string,
  appGroups: readonly string[] = [],
  pushEnvironment?: 'development' | 'production',
) {
  // the simulator reads iOS entitlements from the Mach-O section.
  const entitlements = join(output, 'OneSimulator.entitlements')
  writePlist(entitlements, {
    'application-identifier': bundleId,
    'keychain-access-groups': [bundleId],
    ...(appGroups.length
      ? { 'com.apple.security.application-groups': [...appGroups] }
      : {}),
    ...(pushEnvironment ? { 'aps-environment': pushEnvironment } : {}),
  })
  return [
    '-Xlinker',
    '-sectcreate',
    '-Xlinker',
    '__TEXT',
    '-Xlinker',
    '__entitlements',
    '-Xlinker',
    entitlements,
  ]
}

export function iosAppGroups(app?: OneNativeApp): string[] {
  const ios = app?.ios
  const configured = ios?.entitlements?.['com.apple.security.application-groups']
  const groups = Array.isArray(configured)
    ? configured.filter((group): group is string => typeof group === 'string')
    : []
  if (ios?.widgets) groups.push(ios.widgets.appGroup)
  if (ios?.shareExtension) groups.push(ios.shareExtension.appGroup)
  return [...new Set(groups)]
}

export function iosPushEnvironment(app?: NativeAppManifest) {
  if (app?.notifications?.push || app?.ios?.widgets?.pushNotifications)
    return app.notifications?.apsEnvironment ?? 'development'
}

export function validateIOSAppManifest(app: NativeAppManifest) {
  if (typeof app.name !== 'string' || !/^[a-z][a-z0-9_]*$/i.test(app.name)) {
    throw new Error(
      'app.name must start with a letter: its letters, digits and underscores name the executable',
    )
  }
  if (!app.ios || !/^[a-z][a-z0-9-]*(\.[a-z][a-z0-9-]*)+$/i.test(app.ios.bundleId)) {
    throw new Error('native.app.ios.bundleId must be a reverse-DNS identifier')
  }
  if (
    app.ios.deploymentTarget !== undefined &&
    !/^\d+\.\d+$/.test(app.ios.deploymentTarget)
  ) {
    throw new Error('native.app.ios.deploymentTarget must look like 18.0')
  }
  if (
    app.orientation &&
    !['default', 'portrait', 'landscape'].includes(app.orientation)
  ) {
    throw new Error('native.app.orientation must be default, portrait or landscape')
  }
}

function swiftString(value: string) {
  return (
    '"' +
    value.replace(/["\\\p{Cc}]/gu, (char) => {
      if (char === '"' || char === '\\') return '\\' + char
      return `\\u{${char.charCodeAt(0).toString(16)}}`
    }) +
    '"'
  )
}

export function prepareIOSHeadlessServices(
  app: NativeAppManifest,
  output: string,
  binding: 'swift' | 'objc' = 'swift',
) {
  const actions = iosAppIntentActions(app)
  const background = app.ios?.backgroundTasks
  // every action needs the host that starts without a window; only titled
  // ones generate an intent, the rest are dispatched by the app's own Swift.
  const delivered = actions.length > 0
  // a generated intent keeps its place in the full list as its name, so an
  // untitled action never shifts another action onto a saved shortcut.
  const intents = actions.flatMap((action, index) =>
    action.title === undefined ? [] : [{ ...action, title: action.title, index }],
  )
  if (!delivered && !background) return
  const phrasesOf = (action: NonNullable<typeof intents>[number]) => [
    ...new Set(
      [action.shortcutPhrase, ...(action.shortcutPhrases ?? [])].filter(
        (phrase) => phrase !== undefined,
      ),
    ),
  ]
  const work = join(output, 'app-shell-intents')
  mkdirSync(work, { recursive: true })
  const sources = [join(work, 'OneHeadlessServices.swift')]
  const services = [
    ...(delivered ? ['OneAppIntents'] : []),
    ...(background ? ['OneBackgroundTasks'] : []),
  ]
  const installed = binding === 'objc'
  const controls = installed ? '' : 'import PeachOneControls'
  const register = installed
    ? 'OneRegisterIntentHost(start)'
    : 'OneAppIntentsCoordinator.shared.register(startHost: start)'
  writeText(
    sources[0],
    `${controls || 'import Foundation'}

@_cdecl("PeachRegisterOneHeadlessServices")
func registerOneHeadlessServices(_ start: @convention(block) @escaping () -> Void) {
${delivered ? '  ' + register + '\n' : ''}${background ? '  OneBackgroundTasksCoordinator.shared.register(startHost: start)\n' : ''}}
`,
  )
  if (!intents?.length) return { sources, services }
  const intentSource = join(work, 'OneAppIntents.swift')
  const types = intents.map((action) => {
    const text = action.textParameterTitle
    const dialog = action.resultDialog !== false
    return `struct OneAppIntent${action.index}: AppIntent {
  static let title: LocalizedStringResource = ${swiftString(action.title)}
${action.description ? `  static let description = IntentDescription(${swiftString(action.description)})\n` : ''}${action.openAppWhenRun ? '  static let openAppWhenRun = true\n' : ''}${
      text
        ? `  @Parameter(title: ${swiftString(text)}) var text: String
  static var parameterSummary: some ParameterSummary {
    Summary("${swiftString(action.title).slice(1, -1)} \\(\\.$text)")
  }
`
        : ''
    }
  func perform() async throws -> some IntentResult & ReturnsValue<String>${dialog ? ' & ProvidesDialog' : ''} {
    let result = try await runOneAppIntent(${swiftString(action.id)}, ${text ? 'text' : 'nil'})
    return .result(value: result${dialog ? ', dialog: IntentDialog(stringLiteral: result)' : ''})
  }
}`
  })
  const shortcuts = intents.flatMap((action) => {
    const phrases = phrasesOf(action).map(
      (phrase) =>
        '"' +
        phrase
          .split('{app}')
          .map((part) => swiftString(part).slice(1, -1))
          .join('\\(.applicationName)') +
        '"',
    )
    if (!phrases.length) return []
    return `    AppShortcut(
      intent: OneAppIntent${action.index}(),
      phrases: [${phrases.join(', ')}],
      shortTitle: ${swiftString(action.title)},
      systemImageName: ${swiftString(action.systemImageName ?? 'bolt.fill')}
    )`
  })
  writeText(
    intentSource,
    `import AppIntents
import Foundation
import OneSwiftPackages

// a cancelled invocation is reported as the system expects; any other error
// is OneAppIntentError, which reads as the handler's own words
private func runOneAppIntent(_ id: String, _ text: String?) async throws -> String {
  do {
    return try await OneAppIntents.dispatch(id, payload: text)
  } catch OneAppIntentError.cancelled {
    throw CancellationError()
  }
}

${types.join('\n\n')}
${
  shortcuts.length
    ? `
struct OneAppShortcuts: AppShortcutsProvider {
  static var appShortcuts: [AppShortcut] {
${shortcuts.join('\n')}
  }
}
`
    : ''
}`,
  )
  const protocolList = join(work, 'intent-protocols.json')
  writeText(protocolList, JSON.stringify(['AppIntent', 'AppShortcutsProvider']))
  const constValues = join(work, 'PeachApp.swiftconstvalues')
  return {
    sources: [...sources, intentSource],
    services,
    intent: {
      // the actions whose phrases the generated provider carries
      spoken: intents
        .filter((action) => phrasesOf(action).length)
        .map((action) => action.id),
      work,
      intentSource,
      protocolList,
      constValues,
      flags: [
        '-emit-const-values-path',
        constValues,
        '-const-gather-protocols-list',
        protocolList,
      ],
    },
  }
}

// fields only a generated intent reads, so an untitled action cannot use them
const generatedActionFields = [
  'description',
  'textParameterTitle',
  'shortcutPhrase',
  'shortcutPhrases',
  'systemImageName',
  'openAppWhenRun',
  'resultDialog',
] as const

function iosAppIntentActions(app?: Pick<NativeAppManifest, 'ios'>) {
  const actions = app?.ios?.appIntents?.actions ?? []
  const key = 'native.app.ios.appIntents.actions'
  const seen = new Set<string>()
  for (const [index, action] of actions.entries()) {
    const name = `${key}[${index}]`
    if (typeof action.id !== 'string' || !action.id.trim())
      throw new Error(name + '.id must be a nonempty string')
    if (seen.has(action.id))
      throw new Error(`${name} repeats ${JSON.stringify(action.id)}`)
    seen.add(action.id)
    if (action.title !== undefined) {
      if (typeof action.title !== 'string' || !action.title.trim())
        throw new Error(name + '.title must be a nonempty string')
      const phrases = [action.shortcutPhrase, ...(action.shortcutPhrases ?? [])]
      const unnamed = phrases.find(
        (phrase) => phrase !== undefined && !phrase.includes('{app}'),
      )
      if (unnamed !== undefined)
        throw new Error(
          `${name}: the shortcut phrase ${JSON.stringify(unnamed)} must contain {app}; Apple requires the app name in every phrase.`,
        )
      continue
    }
    const field = generatedActionFields.find((field) => action[field] !== undefined)
    if (field)
      throw new Error(
        `${name}: ${JSON.stringify(action.id)} has no title, so it generates no intent and its ${field} would be dropped. Add a title, or remove ${field} and run the action from your own Swift with OneAppIntents.dispatch.`,
      )
  }
  return actions
}

// what Apple's metadata processor reads from app-owned Swift. the generated
// actions above only need the first two.
const appIntentProtocols = [
  'AppIntent',
  'OpenIntent',
  'AppShortcutsProvider',
  'AppEntity',
  'AppEnum',
  'TransientAppEntity',
  'EntityQuery',
  'EnumerableEntityQuery',
  'EntityStringQuery',
  'EntityPropertyQuery',
  'DynamicOptionsProvider',
]

export type IOSAppIntentPackage = {
  directory: string
  packageId: string
  module: string
  constValues: string
  flags: string[]
  // the files this module compiled from, recorded by the build that compiles it
  sources: string[]
}

// app-owned App Intents stay in the app's Swift package, which keeps its own
// module. gather that module's constants where it compiles, so its intents,
// entities, queries and shortcuts provider reach the metadata.
export function prepareIOSAppIntentPackages(
  app: NativeAppManifest,
  root: string,
  output: string,
) {
  const declared = app.ios?.swiftPackages
  if (declared === undefined) return
  const key = 'native.app.ios.swiftPackages'
  if (!Array.isArray(declared) || !declared.length)
    throw new Error(key + ' must list at least one Swift package directory')
  const work = join(output, 'app-shell-intent-packages')
  mkdirSync(work, { recursive: true })
  const protocolList = join(work, 'intent-protocols.json')
  writeText(protocolList, JSON.stringify(appIntentProtocols))
  const packages = new Map<string, IOSAppIntentPackage>()
  for (const [index, entry] of declared.entries()) {
    const name = `${key}[${index}]`
    if (typeof entry !== 'string' || !entry.trim())
      throw new Error(name + ' must be a directory path')
    const path = resolve(root, entry)
    if (!existsSync(join(path, 'Package.swift')))
      throw new Error(`${name}: ${entry} has no Package.swift`)
    const directory = realpathSync(path)
    const packageId = swiftPackageId(directory)
    if (packages.has(packageId))
      throw new Error(`${name}: ${entry} repeats the Swift package ${packageId}`)
    const module = 'OneSwiftPackage_' + packageId
    const constValues = join(work, module + '.swiftconstvalues')
    packages.set(packageId, {
      directory,
      packageId,
      module,
      constValues,
      flags: [
        '-emit-const-values-path',
        constValues,
        '-const-gather-protocols-list',
        protocolList,
      ],
      sources: [],
    })
  }
  return { work, protocolList, packages }
}

// the Swift packages a build compiles: the ones JavaScript imports from, then
// the listed ones nothing imports. a module is named by its package id, so
// two directories with one id cannot both build.
export function iosAppSwiftPackages(
  linked: readonly string[],
  listed: ReturnType<typeof prepareIOSAppIntentPackages>,
) {
  const directories = new Map<string, string>()
  for (const path of [
    ...linked,
    ...[...(listed?.packages.values() ?? [])].map(({ directory }) => directory),
  ]) {
    const directory = realpathSync(path)
    const id = swiftPackageId(directory)
    const known = directories.get(id)
    if (known !== undefined && known !== directory)
      throw new Error(
        `The Swift packages ${known} and ${directory} share the module name ${id}. Rename one directory.`,
      )
    directories.set(id, directory)
  }
  return [...directories.values()]
}

// whether a compiled app package declares anything Apple's metadata reads
function declaresAppIntents(item: IOSAppIntentPackage) {
  return appIntentProtocols.some(
    (protocol) => intentConformers(item.constValues, protocol).length,
  )
}

// what both iOS builds compile for one app Swift package
export function iosSwiftPackageModule(
  {
    directory,
    packageId,
    defaultViewFiles,
    files,
    glue,
  }: { directory: string } & ReturnType<typeof writeSwiftPackageArtifacts>,
  listed: ReturnType<typeof prepareIOSAppIntentPackages>,
  generated: string,
) {
  // a listed package may reach JavaScript only through One.AppIntents
  const intents = listed?.packages.get(packageId)
  if (defaultViewFiles.length || (!glue && !intents))
    throw new Error(
      'iOS Swift source packages must export a typed view or command: ' + directory,
    )
  const sources = Object.keys(files).map((name) => join(directory, name))
  if (glue) {
    const source = join(generated, packageId + 'NativeSource.swift')
    writeFileSync(source, glue)
    sources.push(source)
  }
  return {
    framework: 'OneSwiftPackage_' + packageId,
    sources,
    flags: [...swiftPackageCompileFlags(directory), ...(intents?.flags ?? [])],
    inputs: intents ? [listed!.protocolList] : [],
    // once the module compiled, with whether it links as a deferred framework
    compiled(deferred: boolean) {
      if (!intents) return
      intents.sources = sources
      // the system finds an intent's type in the app executable before any
      // deferred framework has loaded
      if (deferred && declaresAppIntents(intents))
        throw new Error(
          `The App Intents package ${packageId} cannot link as a deferred framework`,
        )
    },
  }
}

export function prepareIOSWidgetSources(app: NativeAppManifest, output: string) {
  const widgets = app.ios?.widgets
  if (!widgets) return
  const work = join(output, 'app-shell-widgets')
  mkdirSync(work, { recursive: true })
  const config = join(work, 'OneWidgetConfiguration.swift')
  const families = widgets.families ?? ['systemSmall', 'systemMedium']
  if (
    families.some(
      (family) =>
        ![
          'systemSmall',
          'systemMedium',
          'systemLarge',
          'accessoryCircular',
          'accessoryRectangular',
          'accessoryInline',
        ].includes(family),
    )
  )
    throw new Error(
      'native.app.ios.widgets.families must name supported WidgetKit families',
    )
  const source = `import WidgetKit

enum OneWidgetConfiguration {
  static let appGroup = ${swiftString(widgets.appGroup)}
  static let kind = ${swiftString(widgets.kind)}
  static let displayName = ${swiftString(widgets.displayName)}
  static let description = ${swiftString(widgets.description)}
  static let families: [WidgetFamily] = [${families.map((family) => '.' + family).join(', ')}]
}
`
  writeText(config, source)
  const contract = join(widgetsDirectory, 'OneWidgetContract.swift')
  return {
    work,
    extensionSources: [config, contract, join(widgetsDirectory, 'OneWidget.swift')],
    hostSwift: [config, contract, join(widgetsDirectory, 'OneWidgetsService.swift')],
  }
}

function iosTool(sdk: string, tool: string) {
  // runner-toolchain-platform: darwin
  return execFileSync('xcrun', ['--sdk', sdk, '--find', tool], {
    encoding: 'utf8',
    windowsHide: true,
  }).trim()
}

function xcodeBuildVersion() {
  // runner-toolchain-platform: darwin
  const version = execFileSync('xcodebuild', ['-version'], {
    encoding: 'utf8',
    windowsHide: true,
  }).match(/^Build version (\S+)$/m)?.[1]
  if (!version) throw new Error('xcodebuild did not report a build version')
  return version
}

function compileAppIntentsMetadata({
  version = xcodeBuildVersion(),
  module,
  sdk,
  sdkPath,
  deploymentTarget,
  work,
  staging,
  sources,
  constValues,
  staticMetadata = [],
}: {
  version?: string
  module: string
  sdk: string
  sdkPath: string
  deploymentTarget: string
  work: string
  staging: string
  sources: string[]
  constValues: string
  // extracted metadata of the modules linked into this one's executable
  staticMetadata?: string[]
}) {
  const findTool = (tool: string) => iosTool(sdk, tool)
  const swift = findTool('swiftc')
  const files = join(work, 'metadata-sources.txt')
  const values = join(work, 'metadata-constants.txt')
  writeFileSync(files, sources.join('\n') + '\n')
  writeFileSync(values, constValues + '\n')
  const merged = join(work, 'metadata-static.txt')
  if (staticMetadata.length) writeFileSync(merged, staticMetadata.join('\n') + '\n')
  const target = `arm64-apple-ios${deploymentTarget}${sdk === 'iphonesimulator' ? '-simulator' : ''}`
  execFileSync(
    findTool('appintentsmetadataprocessor'),
    [
      '--output',
      staging,
      '--toolchain-dir',
      dirname(dirname(dirname(swift))),
      '--module-name',
      module,
      '--sdk-root',
      sdkPath,
      '--xcode-version',
      version,
      '--platform-family',
      'iOS',
      '--deployment-target',
      deploymentTarget,
      '--target-triple',
      target,
      '--source-file-list',
      files,
      '--swift-const-vals-list',
      values,
      ...(staticMetadata.length ? ['--static-metadata-file-list', merged] : []),
    ],
    { stdio: 'inherit', windowsHide: true },
  )
}

type IntentModule = {
  name: string
  work: string
  sources: string[]
  constValues: string
  // where a build error should point
  origin: string
}

const intentActionsFile = 'Metadata.appintents/extract.actionsdata'

// the types of one compiled module that conform to an App Intents protocol,
// as the Swift compiler reported them.
function intentConformers(constValues: string, protocol: string) {
  const types: unknown = JSON.parse(readFileSync(constValues, 'utf8'))
  if (!Array.isArray(types)) return []
  return types.flatMap((type: unknown) => {
    if (!type || typeof type !== 'object') return []
    const name: unknown = Reflect.get(type, 'typeName')
    const conformances: unknown = Reflect.get(type, 'conformances')
    return typeof name === 'string' &&
      Array.isArray(conformances) &&
      conformances.includes('AppIntents.' + protocol)
      ? [name]
      : []
  })
}

function readIntentMetadata(root: string) {
  const data: unknown = JSON.parse(readFileSync(join(root, intentActionsFile), 'utf8'))
  const keys = (field: string) => {
    const value: unknown = data && typeof data === 'object' ? Reflect.get(data, field) : 0
    return value && typeof value === 'object' ? Object.keys(value) : []
  }
  return {
    actions: keys('actions'),
    entities: keys('entities'),
    queries: keys('queries'),
    shortcuts: keys('autoShortcuts').length,
  }
}

// Xcode trains spoken phrases apart from extracting the action definitions.
// without the archive, Siri knows the shortcuts but cannot match their phrases.
function trainIOSAppShortcutPhrases({
  sdk,
  bundle,
  metadata,
  work,
}: {
  sdk: string
  bundle: string
  metadata: string
  work: string
}) {
  const info = join(bundle, 'Info.plist')
  const plist = (key: string) =>
    // runner-toolchain-platform: darwin
    execFileSync('plutil', ['-extract', key, 'raw', '-o', '-', info], {
      encoding: 'utf8',
      windowsHide: true,
    }).trim()
  const training = join(work, 'training')
  rmSync(training, { recursive: true, force: true })
  mkdirSync(training, { recursive: true })
  rmSync(join(bundle, 'Metadata.appintents/nlu'), { recursive: true, force: true })
  // the processor trains nothing and exits zero without a development region.
  plist('CFBundleDevelopmentRegion')
  execFileSync(
    iosTool(sdk, 'appintentsnltrainingprocessor'),
    [
      '--infoplist-path',
      info,
      '--temp-dir-path',
      training,
      '--bundle-id',
      plist('CFBundleIdentifier'),
      '--product-path',
      bundle,
      '--extracted-metadata-path',
      metadata,
      '--archive-ssu-assets',
    ],
    { stdio: 'inherit', windowsHide: true },
  )
  // the archive lands under the product, which the metadata is not part of yet
  const archived = join(bundle, 'Metadata.appintents/nlu')
  const archive = join(metadata, 'nlu')
  if (archived !== archive && existsSync(archived)) {
    rmSync(archive, { recursive: true, force: true })
    renameSync(archived, archive)
  }
  if (!statSync(join(archive, 'nlu.lzfse'), { throwIfNoEntry: false })?.size)
    throw new Error(
      'Xcode trained no App Shortcut phrases: Metadata.appintents has no nlu archive',
    )
}

export function buildIOSAppIntentsMetadata({
  bundle,
  output,
  sdk,
  sdkPath,
  deploymentTarget,
  intent,
  packages,
}: {
  bundle: string
  output: string
  sdk: string
  sdkPath: string
  deploymentTarget: string
  intent: NonNullable<ReturnType<typeof prepareIOSHeadlessServices>>['intent']
  packages?: ReturnType<typeof prepareIOSAppIntentPackages>
}) {
  const modules: IntentModule[] = []
  if (intent)
    modules.push({
      name: 'PeachApp',
      work: intent.work,
      sources: [intent.intentSource],
      constValues: intent.constValues,
      origin: 'native.app.ios.appIntents.actions',
    })
  for (const item of packages?.packages.values() ?? []) {
    if (!item.sources.length)
      throw new Error(`The App Intents package ${item.directory} was not compiled`)
    if (!declaresAppIntents(item)) continue
    const work = join(packages!.work, item.module)
    mkdirSync(work, { recursive: true })
    modules.push({
      name: item.module,
      work,
      sources: item.sources,
      constValues: item.constValues,
      origin: item.directory,
    })
  }
  if (!modules.length) {
    rmSync(join(bundle, 'Metadata.appintents'), { recursive: true, force: true })
    return
  }
  // one cache per app output, whichever modules this build has, so a build
  // never reuses metadata another module set installed
  const work = join(output, 'app-shell-intents-metadata')
  const version = xcodeBuildVersion()
  const cache = join(work, 'metadata')
  const filled = (path: string) => statSync(path, { throwIfNoEntry: false })?.size
  const hasActions = (root: string) =>
    ['extract.actionsdata', 'version.json'].every((file) =>
      filled(join(root, 'Metadata.appintents', file)),
    )
  if (
    !hasActions(bundle) ||
    (readIntentMetadata(bundle).shortcuts &&
      !filled(join(bundle, 'Metadata.appintents/nlu/nlu.lzfse')))
  )
    rmSync(join(cache, 'receipt.json'), { force: true })
  const key = createHash('sha256').update(
    JSON.stringify([
      sdk,
      sdkPath,
      deploymentTarget,
      version,
      modules.map((module) => [module.name, module.sources.length]),
    ]),
  )
  // phrase training reads the app's name, identifier and region from Info.plist
  for (const path of [
    ...modules.flatMap((module) => [...module.sources, module.constValues]),
    join(sdkPath, 'SDKSettings.json'),
    join(bundle, 'Info.plist'),
  ]) {
    key.update(readFileSync(path))
  }
  installShellStep(bundle, cache, key.digest('hex'), (staging) => {
    // the metadata names one provider, and a merge keeps only the provider,
    // phrases and training of the module it runs for. that module must be the
    // one that owns the app's AppShortcutsProvider.
    const providers = modules.flatMap((module) =>
      intentConformers(module.constValues, 'AppShortcutsProvider').map((type) => ({
        module,
        type,
      })),
    )
    if (providers.length > 1)
      throw new Error(
        'iOS reads one AppShortcutsProvider per app, and this app has ' +
          providers.length +
          ': ' +
          providers
            .map(({ module, type }) =>
              module.name === 'PeachApp'
                ? `the one One generates for the shortcut phrases of ${intent!.spoken.map((id) => JSON.stringify(id)).join(', ')}`
                : `${type.slice(module.name.length + 1)} in ${module.origin}`,
            )
            .join(' and ') +
          '. The phrases of all but one would be dropped. Keep a single provider.',
      )
    const main = providers[0]?.module ?? modules[0]!
    const extract = (module: IntentModule, root: string, staticMetadata: string[]) => {
      compileAppIntentsMetadata({
        version,
        module: module.name,
        sdk,
        sdkPath,
        deploymentTarget,
        work: module.work,
        staging: root,
        sources: module.sources,
        constValues: module.constValues,
        staticMetadata,
      })
      if (!hasActions(root))
        throw new Error('Xcode produced no App Intents metadata for ' + module.origin)
    }
    const linked = modules
      .filter((module) => module !== main)
      .map((module) => {
        const root = join(module.work, 'metadata')
        rmSync(root, { recursive: true, force: true })
        mkdirSync(root, { recursive: true })
        extract(module, root, [])
        return { module, root }
      })
    extract(
      main,
      staging,
      linked.map(({ root }) => join(root, intentActionsFile)),
    )
    // the merge exits zero when it drops a module, so compare what went in.
    const merged = readIntentMetadata(staging)
    for (const { module, root } of linked) {
      const own = readIntentMetadata(root)
      for (const kind of ['actions', 'entities', 'queries'] as const) {
        const missing = own[kind].filter((name) => !merged[kind].includes(name))
        if (missing.length)
          throw new Error(
            `Xcode dropped the App Intents ${kind} ${missing.join(', ')} of ${module.origin} from the app's metadata`,
          )
      }
      if (own.shortcuts)
        throw new Error(
          `Xcode would drop the App Shortcuts of ${module.origin} from the app's metadata`,
        )
    }
    if (merged.shortcuts)
      trainIOSAppShortcutPhrases({
        sdk,
        bundle,
        metadata: join(staging, 'Metadata.appintents'),
        work,
      })
  })
}

export function buildIOSWidgetExtension({
  app,
  bundle,
  output,
  sdk,
  sdkPath,
  deploymentTarget,
  sources,
}: {
  app?: NativeAppManifest
  bundle: string
  output: string
  sdk: string
  sdkPath: string
  deploymentTarget: string
  sources: ReturnType<typeof prepareIOSWidgetSources>
}) {
  const widgets = app?.ios?.widgets
  const extension = join(bundle, 'PlugIns/OneWidgets.appex')
  if (!sources || !app?.ios || !widgets) {
    if (existsSync(extension)) rmSync(extension, { recursive: true })
    return
  }
  mkdirSync(extension, { recursive: true })
  const simulator = sdk === 'iphonesimulator'
  const bundleId = `${app.ios.bundleId}.widgets`
  const binary = join(extension, 'OneWidgets')
  const target = `arm64-apple-ios${deploymentTarget}${simulator ? '-simulator' : ''}`
  const args = [
    '--sdk',
    sdk,
    'swiftc',
    '-sdk',
    sdkPath,
    '-target',
    target,
    '-O',
    '-whole-module-optimization',
    '-application-extension',
    ...((widgets.families?.length ?? 1) > 0 ? ['-D', 'ONE_TIMELINE_WIDGET'] : []),
    '-Xlinker',
    '-e',
    '-Xlinker',
    '_NSExtensionMain',
    ...(simulator
      ? simulatorEntitlementLinkFlags(sources.work, bundleId, [widgets.appGroup])
      : ['-g']),
    '-module-name',
    'OneWidgets',
    ...sources.extensionSources,
  ]
  const key = createHash('sha256').update(JSON.stringify(args))
  key.update(readFileSync(join(sdkPath, 'SDKSettings.json')))
  key.update(readFileSync(frameworkFile('packages/one-v3/src/build/ios/iosAppShell.ts')))
  if (simulator) key.update(widgets.appGroup).update(bundleId)
  for (const source of sources.extensionSources) key.update(readFileSync(source))
  installShellStep(
    extension,
    join(sources.work, 'compile'),
    key.digest('hex'),
    (staging) => {
      const constValues = join(sources.work, 'OneWidgets.swiftconstvalues')
      const protocols = join(sources.work, 'intent-protocols.json')
      writeFileSync(protocols, JSON.stringify(['AppIntent']))
      // runner-toolchain-platform: darwin
      execFileSync(
        'xcrun',
        [
          ...args,
          '-emit-const-values-path',
          constValues,
          '-const-gather-protocols-list',
          protocols,
          '-o',
          join(staging, 'OneWidgets'),
        ],
        { stdio: 'inherit', windowsHide: true },
      )
      if (!simulator) saveIOSSymbols(join(staging, 'OneWidgets'), output)
      compileAppIntentsMetadata({
        module: 'OneWidgets',
        sdk,
        sdkPath,
        deploymentTarget,
        work: sources.work,
        staging,
        sources: sources.extensionSources,
        constValues,
      })
    },
  )
  writePlist(join(extension, 'Info.plist'), {
    CFBundleDevelopmentRegion: 'en',
    CFBundleDisplayName: widgets.displayName,
    CFBundleExecutable: 'OneWidgets',
    CFBundleIdentifier: bundleId,
    CFBundleInfoDictionaryVersion: '6.0',
    CFBundleName: 'OneWidgets',
    CFBundlePackageType: 'XPC!',
    CFBundleShortVersionString: app.version ?? '1.0',
    CFBundleVersion: app.ios.buildNumber ?? '1',
    CFBundleSupportedPlatforms: [simulator ? 'iPhoneSimulator' : 'iPhoneOS'],
    MinimumOSVersion: deploymentTarget,
    UIDeviceFamily: app.ios.tablet ? [1, 2] : [1],
    UIRequiredDeviceCapabilities: ['arm64'],
    NSExtension: { NSExtensionPointIdentifier: 'com.apple.widgetkit-extension' },
  })
  const entitlements = simulator
    ? undefined
    : join(sources.work, 'OneWidgets.entitlements')
  if (entitlements) {
    writePlist(entitlements, {
      'com.apple.security.application-groups': [widgets.appGroup],
    })
  }
  signIOSApp({ bundle: extension, output: sources.work, binary, entitlements })
}

export function buildIOSShareExtension({
  app,
  bundle,
  output,
  root,
  sdk,
  sdkPath,
  deploymentTarget,
}: {
  app?: OneNativeApp
  bundle: string
  output: string
  root: string
  sdk: string
  sdkPath: string
  deploymentTarget: string
}) {
  const share = app?.ios?.shareExtension
  const extension = join(bundle, 'PlugIns/OneShareExtension.appex')
  if (!share || !app?.ios) {
    if (existsSync(extension)) rmSync(extension, { recursive: true })
    return
  }
  const field = 'native.app.ios.shareExtension'
  if (!/^group\.[a-z0-9-]+(?:\.[a-z0-9-]+)*$/i.test(share.appGroup))
    throw new Error(`${field}.appGroup must be an App Group identifier`)
  if (!/^[a-z_][a-z0-9_]*$/i.test(share.principalClass))
    throw new Error(`${field}.principalClass must be a Swift class name`)
  if (
    !Array.isArray(share.sources) ||
    !share.sources.length ||
    !share.sources.every((file) => typeof file === 'string' && file.endsWith('.swift'))
  )
    throw new Error(`${field}.sources must name Swift source files`)
  const activation: Plist = {}
  if (share.accepts?.text === true) activation.NSExtensionActivationSupportsText = true
  for (const [name, key] of [
    ['webURLs', 'NSExtensionActivationSupportsWebURLWithMaxCount'],
    ['images', 'NSExtensionActivationSupportsImageWithMaxCount'],
    ['videos', 'NSExtensionActivationSupportsMovieWithMaxCount'],
    ['files', 'NSExtensionActivationSupportsFileWithMaxCount'],
  ] as const) {
    const count = share.accepts?.[name]
    if (count === undefined) continue
    if (!Number.isSafeInteger(count) || count < 1)
      throw new Error(`${field}.accepts.${name} must be a positive integer`)
    activation[key] = count
  }
  if (!Object.keys(activation).length)
    throw new Error(`${field}.accepts must declare at least one supported type`)

  const work = join(output, 'app-shell-share-extension')
  mkdirSync(work, { recursive: true })
  mkdirSync(extension, { recursive: true })
  const simulator = sdk === 'iphonesimulator'
  const executable = 'OneShareExtension'
  const bundleId = `${app.ios.bundleId}.share`
  const sources = [
    'OneShareComposeViewController',
    'OneShareTargetConfiguration',
    'OneShareTargetIntake',
    'OneShareTargetSubmissionCoordinator',
    'OneShareTargetViewController',
    '../ShareTargetStore/OneShareTargetAdapter',
    '../ShareTargetStore/OneShareTargetDraftStore',
  ].map((name) => join(shareTargetDirectory, name + '.swift'))
  sources.push(...share.sources.map((file) => resolve(root, file)))
  const args = [
    '--sdk',
    sdk,
    'swiftc',
    '-sdk',
    sdkPath,
    '-target',
    `arm64-apple-ios${deploymentTarget}${simulator ? '-simulator' : ''}`,
    '-O',
    '-whole-module-optimization',
    '-application-extension',
    '-Xlinker',
    '-e',
    '-Xlinker',
    '_NSExtensionMain',
    ...(simulator
      ? simulatorEntitlementLinkFlags(work, bundleId, [share.appGroup])
      : ['-g']),
    '-module-name',
    executable,
    ...sources,
  ]
  const key = createHash('sha256').update(JSON.stringify(args))
  key.update(readFileSync(join(sdkPath, 'SDKSettings.json')))
  key.update(readFileSync(frameworkFile('packages/one-v3/src/build/ios/iosAppShell.ts')))
  if (simulator) key.update(bundleId).update(share.appGroup)
  for (const source of sources) key.update(readFileSync(source))
  installShellStep(extension, join(work, 'compile'), key.digest('hex'), (staging) => {
    // runner-toolchain-platform: darwin
    execFileSync('xcrun', [...args, '-o', join(staging, executable)], {
      stdio: 'inherit',
      windowsHide: true,
    })
    if (!simulator) saveIOSSymbols(join(staging, executable), output)
  })
  writePlist(join(extension, 'Info.plist'), {
    CFBundleDevelopmentRegion: 'en',
    CFBundleDisplayName: share.displayName ?? app.name,
    CFBundleExecutable: executable,
    CFBundleIdentifier: bundleId,
    CFBundleInfoDictionaryVersion: '6.0',
    CFBundleName: executable,
    CFBundlePackageType: 'XPC!',
    CFBundleShortVersionString: app.version ?? '1.0',
    CFBundleVersion: app.ios.buildNumber ?? '1',
    CFBundleSupportedPlatforms: [simulator ? 'iPhoneSimulator' : 'iPhoneOS'],
    MinimumOSVersion: deploymentTarget,
    UIDeviceFamily: app.ios.tablet ? [1, 2] : [1],
    UIRequiredDeviceCapabilities: ['arm64'],
    NSExtension: {
      NSExtensionPointIdentifier: 'com.apple.share-services',
      NSExtensionPrincipalClass: `${executable}.${share.principalClass}`,
      NSExtensionAttributes: { NSExtensionActivationRule: activation },
    },
  })
  const entitlements = simulator
    ? undefined
    : join(work, 'OneShareExtension.entitlements')
  if (entitlements)
    writePlist(entitlements, {
      'com.apple.security.application-groups': [share.appGroup],
    })
  signIOSApp({
    bundle: extension,
    output: work,
    binary: join(extension, executable),
    entitlements,
  })
}

export function writeIOSAppMetadata({
  app,
  schemes = [app?.scheme ?? []].flat(),
  fontFiles = (app?.fonts ?? []).map((file) => basename(file)),
  bundle,
  output,
  executable,
  sdk,
  deploymentTarget,
  react,
  devURL,
  moduleContract,
  assetInfo,
  launchScreen,
  embeddedProgram,
  images,
}: {
  app?: OneNativeApp
  schemes?: string[]
  fontFiles?: string[]
  bundle: string
  output: string
  executable: string
  // the linked Mach-O images whose privacy frameworks need purpose strings
  images?: readonly string[]
  sdk: 'iphoneos' | 'iphonesimulator'
  deploymentTarget: string
  react: boolean
  devURL: URL | null
  // hash of the compiled modules a module update may bind to
  moduleContract?: string
  assetInfo?: Plist
  launchScreen?: boolean
  embeddedProgram?: string
}) {
  const ios = app?.ios
  const phoneOrientations = {
    default: [...portrait, ...landscape],
    portrait,
    landscape,
  }
  const info: Plist = {
    CFBundleDevelopmentRegion: 'en',
    CFBundleExecutable: executable,
    CFBundleIdentifier:
      ios?.bundleId ?? (react ? 'dev.peach.react-host' : 'dev.peach.core-host'),
    CFBundleInfoDictionaryVersion: '6.0',
    CFBundleName: app?.name ?? executable,
    CFBundlePackageType: 'APPL',
    CFBundleShortVersionString: app?.version ?? '1.0',
    CFBundleSupportedPlatforms: [sdk === 'iphoneos' ? 'iPhoneOS' : 'iPhoneSimulator'],
    CFBundleVersion: ios?.buildNumber ?? '1',
    CADisableMinimumFrameDurationOnPhone: true,
    LSRequiresIPhoneOS: true,
    UIApplicationSceneManifest: { UIApplicationSupportsMultipleScenes: false },
    UIDeviceFamily: ios?.tablet ? [1, 2] : [1],
    UIRequiredDeviceCapabilities: app ? ['arm64'] : ['arm64', 'metal'],
    ...(launchScreen
      ? { UILaunchStoryboardName: 'LaunchScreen' }
      : { UILaunchScreen: {} }),
  }
  if (app) {
    info.CFBundleDisplayName = app.displayName ?? app.name
    info.UISupportedInterfaceOrientations = app.orientation
      ? phoneOrientations[app.orientation]
      : [portrait[0]!]
    info['UISupportedInterfaceOrientations~ipad'] = [...landscape, ...portrait]
    info.NSAppTransportSecurity = ios?.appTransportSecurity ?? {
      NSAllowsArbitraryLoads: false,
      NSAllowsLocalNetworking: true,
    }
  }
  if (schemes.length) {
    if (schemes.some((scheme) => !/^[a-z][a-z0-9+.-]*$/i.test(scheme))) {
      throw new Error('native and router linking schemes must be valid URL schemes')
    }
    info.CFBundleURLTypes = [{ CFBundleTypeRole: 'Editor', CFBundleURLSchemes: schemes }]
  }
  if (ios?.usesNonExemptEncryption !== undefined)
    info.ITSAppUsesNonExemptEncryption = ios.usesNonExemptEncryption
  if (ios?.accentColor) info.NSAccentColorName = 'AccentColor'
  if (ios?.fileSharing) {
    info.UIFileSharingEnabled = true
    info.LSSupportsOpeningDocumentsInPlace = true
  }
  if (app?.notifications) info.OneNativeNotificationsEnabled = true
  if (app?.notifications?.push) info.OneNativeNotificationsPush = true
  if (ios?.widgets) info.NSSupportsLiveActivities = true
  if (fontFiles.length) info.UIAppFonts = fontFiles
  if (app?.userInterfaceStyle) {
    info.UIUserInterfaceStyle = {
      automatic: 'Automatic',
      light: 'Light',
      dark: 'Dark',
    }[app.userInterfaceStyle]
  }
  if (app?.photoLibrary?.readWrite !== undefined)
    info.PHPhotoLibraryPreventAutomaticLimitedAccessAlert = true

  const refresh = ios?.backgroundTasks?.refresh ?? []
  const processing = ios?.backgroundTasks?.processing ?? []
  const modes = [
    ...(app?.pictureInPicture || app?.audio?.background ? ['audio'] : []),
    ...(app?.location?.background ? ['location'] : []),
    ...(refresh.length ? ['fetch'] : []),
    ...(processing.length ? ['processing'] : []),
  ]
  if (modes.length) info.UIBackgroundModes = modes
  if (refresh.length || processing.length) {
    info.BGTaskSchedulerPermittedIdentifiers = [...refresh, ...processing]
    info.OneBackgroundRefreshTaskIdentifiers = refresh
    info.OneBackgroundProcessingTaskIdentifiers = processing
  }
  if (ios?.appIntents?.actions)
    info.OneAppIntentIdentifiers = iosAppIntentActions(app).map(({ id }) => id)

  if (app?.updates) info.OneUpdatesRuntimeVersion = app.updates.runtimeVersion
  const updatable =
    react && !devURL && app?.updates?.url && process.env.ONE_UPDATES_PUBLIC_KEY
  if (updatable && !embeddedProgram)
    throw new Error('One updates require the embedded program')
  const embedded =
    updatable && embeddedProgram
      ? embeddedUpdate({
          app,
          platform: 'iOS',
          identity: [ios?.bundleId, app?.version, ios?.buildNumber, moduleContract],
          program: embeddedProgram,
          receipt: join(output, 'app-shell-embedded-update.json'),
          loopback: sdk === 'iphonesimulator' ? ['localhost', '127.0.0.1', '[::1]'] : [],
        })
      : undefined
  if (embedded) {
    info.OneUpdatesURL = embedded.url
    info.OneUpdatesPublicKey = embedded.publicKey
    info.OneUpdatesEmbeddedId = embedded.embeddedId
    info.OneUpdatesEmbeddedCreatedAt = embedded.embeddedCreatedAt
    if (moduleContract) info.OneUpdatesModuleContract = moduleContract
  }

  const descriptions = {
    NSCameraUsageDescription: app?.imagePicker?.camera,
    NSMicrophoneUsageDescription:
      app?.audio?.microphone ?? app?.speech?.microphone ?? app?.imagePicker?.microphone,
    NSPhotoLibraryAddUsageDescription: app?.photoLibrary?.addOnly,
    NSPhotoLibraryUsageDescription: app?.photoLibrary?.readWrite,
    NSContactsUsageDescription: app?.contacts?.usage,
    NSCalendarsFullAccessUsageDescription: app?.calendar?.usage,
    NSRemindersFullAccessUsageDescription: app?.calendar?.remindersUsage,
    NSLocationWhenInUseUsageDescription: app?.location?.whenInUse,
    NSLocationAlwaysAndWhenInUseUsageDescription: app?.location?.alwaysAndWhenInUse,
    NSMotionUsageDescription: app?.pedometer?.usage,
    NSFaceIDUsageDescription: ios?.faceIdUsageDescription,
    NSSpeechRecognitionUsageDescription: app?.speech?.recognition,
  }
  for (const [key, value] of Object.entries(descriptions)) {
    if (value !== undefined) info[key] = value
  }

  Object.assign(info, assetInfo, ios?.infoPlist)
  if (images)
    defaultIOSPurposeStrings(info, images, app?.displayName ?? app?.name ?? executable)
  info.MinimumOSVersion = deploymentTarget
  if (react) info.OneV3App = true
  if (ios?.diagnostics === true) info.OneV3InternalDiagnostics = true
  else delete info.OneV3InternalDiagnostics
  if (devURL) {
    info.PeachBundleURL = devURL.href
    info.NSLocalNetworkUsageDescription ??=
      'Connect to your development server for live updates.'
    if (!info.NSAppTransportSecurity)
      info.NSAppTransportSecurity = { NSAllowsLocalNetworking: true }
  }
  writePlist(join(bundle, 'Info.plist'), info, app?.name)

  const entitlements: Plist = {}
  const pushEnvironment = iosPushEnvironment(app)
  if (pushEnvironment) entitlements['aps-environment'] = pushEnvironment
  if (ios?.associatedDomains?.length)
    entitlements['com.apple.developer.associated-domains'] = ios.associatedDomains
  if (ios?.usesAppleSignIn) entitlements['com.apple.developer.applesignin'] = ['Default']
  Object.assign(entitlements, ios?.entitlements)
  const appGroups = iosAppGroups(app)
  if (appGroups.length) entitlements['com.apple.security.application-groups'] = appGroups
  if (sdk === 'iphonesimulator') {
    delete entitlements['com.apple.developer.kernel.extended-virtual-addressing']
    delete entitlements['com.apple.developer.kernel.increased-memory-limit']
  }
  if (Object.keys(entitlements).length) {
    const file = join(output, 'App.entitlements')
    writePlist(file, entitlements)
    return file
  }
}

type ShellStep = { key: string; files: string[] }

function installShellStep(
  bundle: string,
  cache: string,
  key: string,
  build: (staging: string) => void | Promise<void>,
  retainedFiles?: ReadonlySet<string>,
) {
  const receipt = join(cache, 'receipt.json')
  const previous: ShellStep | undefined = existsSync(receipt)
    ? JSON.parse(readFileSync(receipt, 'utf8'))
    : undefined
  if (
    previous?.key === key &&
    previous.files.every((file) => existsSync(join(bundle, file)))
  )
    return
  const staging = join(cache, 'staging')
  rmSync(staging, { recursive: true, force: true })
  mkdirSync(staging, { recursive: true })
  const built = build(staging)
  if (built) return built.then(install)
  install()

  function install() {
    const files = readdirSync(staging)
    for (const file of previous?.files ?? []) {
      if (!retainedFiles?.has(file.toLowerCase()))
        rmSync(join(bundle, file), { recursive: true, force: true })
    }
    for (const file of files) {
      const destination = join(bundle, file)
      rmSync(destination, { recursive: true, force: true })
      renameSync(join(staging, file), destination)
    }
    writeFileSync(receipt, JSON.stringify({ key, files } satisfies ShellStep))
  }
}

export function installIOSAppFramework({
  source,
  name,
  bundle,
  output,
}: {
  source?: string
  name: string
  bundle: string
  output: string
}) {
  const frameworks = join(bundle, 'Frameworks')
  if (!source) {
    rmSync(join(frameworks, name), { recursive: true, force: true })
    return
  }
  const key = createHash('sha256')
  hashDirectory(key, source, true)
  installShellStep(
    frameworks,
    join(output, 'app-shell-frameworks', name),
    key.digest('hex'),
    (staging) => {
      const framework = join(staging, name)
      cpSync(source, framework, { recursive: true, verbatimSymlinks: true })
      // runner-toolchain-platform: darwin
      execFileSync('codesign', ['-f', '-s', '-', framework], { windowsHide: true })
    },
  )
}

export function installIOSAppDeferredFrameworks(
  sources: string[],
  bundle: string,
  output: string,
  sdk: string,
) {
  const key = createHash('sha256').update(sdk)
  key.update(readFileSync(frameworkFile('packages/one-v3/src/build/ios/iosAppShell.ts')))
  for (const source of sources) {
    key.update(basename(source))
    hashDirectory(key, source, true)
  }
  installShellStep(
    join(bundle, 'Frameworks'),
    join(output, 'app-shell-deferred-frameworks.json'),
    key.digest('hex'),
    (staging) => {
      for (const source of sources) {
        const target = join(staging, basename(source))
        cpSync(source, target, { recursive: true, verbatimSymlinks: true })
        if (sdk === 'iphoneos')
          saveIOSSymbols(join(target, basename(source, '.framework')), output)
        // runner-toolchain-platform: darwin
        execFileSync('codesign', ['-f', '-s', '-', target], { windowsHide: true })
      }
    },
  )
}

function colorSet(light: string, dark?: string) {
  const colors = [light, dark].flatMap((hex, index) => {
    if (!hex) return []
    if (!/^#[a-f\d]{6}$/i.test(hex)) throw new Error(`invalid sRGB color ${hex}`)
    const components = [1, 3, 5].map(
      (offset) => parseInt(hex.slice(offset, offset + 2), 16) / 255,
    )
    return [
      {
        idiom: 'universal',
        ...(index ? { appearances: [{ appearance: 'luminosity', value: 'dark' }] } : {}),
        color: {
          'color-space': 'srgb',
          components: {
            // actool treats integer strings as bytes and decimal strings as normalized channels.
            red: components[0].toFixed(8),
            green: components[1].toFixed(8),
            blue: components[2].toFixed(8),
            alpha: '1.00000000',
          },
        },
      },
    ]
  })
  return colors
}

function writeAsset(folder: string, entries: Record<string, unknown>) {
  mkdirSync(folder, { recursive: true })
  writeFileSync(
    join(folder, 'Contents.json'),
    JSON.stringify({
      ...entries,
      info: { author: 'xcode', version: 1 },
    }),
  )
}

function launchStoryboard(
  width: number,
  height: number,
  cover: boolean,
  background: boolean,
) {
  const fill = (item: string) =>
    ['top', 'bottom', 'leading', 'trailing']
      .map(
        (edge) =>
          `<constraint firstItem="${item}" firstAttribute="${edge}" secondItem="root" secondAttribute="${edge}" id="${item}-${edge}"/>`,
      )
      .join('')
  const centered = ['centerX', 'centerY']
    .map(
      (axis) =>
        `<constraint firstItem="artwork" firstAttribute="${axis}" secondItem="root" secondAttribute="${axis}" id="artwork-${axis}"/>`,
    )
    .join('')
  return `<?xml version="1.0" encoding="UTF-8"?>
<document type="com.apple.InterfaceBuilder3.CocoaTouch.Storyboard.XIB" version="3.0" toolsVersion="15702" targetRuntime="iOS.CocoaTouch" propertyAccessControl="none" useAutolayout="YES" launchScreen="YES" useTraitCollections="YES" useSafeAreas="YES" colorMatched="YES" initialViewController="launch-controller">
  <device id="retina6_12" orientation="portrait" appearance="light"/>
  <dependencies>
    <deployment identifier="iOS"/>
    <plugIn identifier="com.apple.InterfaceBuilder.IBCocoaTouchPlugin" version="15704"/>
    <capability name="documents saved in the Xcode 8 format" minToolsVersion="8.0"/>
  </dependencies>
  <scenes>
    <scene sceneID="launch-scene">
      <objects>
        <viewController id="launch-controller" sceneMemberID="viewController">
          <view key="view" contentMode="scaleToFill" id="root">
            <rect key="frame" x="0" y="0" width="390" height="844"/>
            <subviews>
              ${background ? '<imageView userInteractionEnabled="NO" contentMode="scaleAspectFill" image="SplashBackgroundImage" translatesAutoresizingMaskIntoConstraints="NO" id="background"/>' : ''}
              <imageView userInteractionEnabled="NO" contentMode="${cover ? 'scaleAspectFill' : 'scaleAspectFit'}" image="Splash" translatesAutoresizingMaskIntoConstraints="NO" id="artwork"/>
            </subviews>
            <color key="backgroundColor" name="SplashBackground"/>
            <constraints>
              ${background ? fill('background') : ''}
              ${
                cover
                  ? fill('artwork')
                  : `${centered}
              <constraint firstItem="artwork" firstAttribute="width" constant="${width}" id="artwork-width"/>
              <constraint firstItem="artwork" firstAttribute="height" constant="${height}" id="artwork-height"/>`
              }
            </constraints>
          </view>
        </viewController>
        <placeholder placeholderIdentifier="IBFirstResponder" id="launch-responder" sceneMemberID="firstResponder"/>
      </objects>
    </scene>
  </scenes>
  <resources>
    <image name="Splash" width="${width}" height="${height}"/>
    ${background ? '<image name="SplashBackgroundImage" width="390" height="844"/>' : ''}
    <namedColor name="SplashBackground"><color red="0" green="0" blue="0" alpha="1" colorSpace="custom" customColorSpace="sRGB"/></namedColor>
  </resources>
</document>
`
}

export function compileIOSAppImageTool(output: string) {
  const source = frameworkFile('packages/one-v3/src/build/ios/ios-app-image.swift')
  // runner-toolchain-platform: darwin
  execFileSync('xcrun', ['--sdk', 'macosx', 'swiftc', '-O', source, '-o', output], {
    stdio: 'inherit',
    windowsHide: true,
  })
  return output
}

// the app shell's own inputs: icons, launch screen, accent and asset catalog, with
// the contents of every file they name
export function iosAppShellKey(app: NativeAppManifest | undefined, root: string) {
  const ios = app?.ios
  type Icon = NonNullable<NativeAppManifest['icon']>
  const icon: Pick<Icon, 'source'> & Partial<Icon> = app?.icon ?? {
    source: frameworkFile('packages/one-v3/src/build/one-icon.png'),
  }
  const alternates = app?.alternateIcons
  const splash = app?.splash
  const customCatalog = ios?.assetCatalog && resolve(root, ios.assetCatalog)
  const key = createHash('sha256').update(
    JSON.stringify([
      icon,
      alternates,
      splash,
      ios?.accentColor,
      customCatalog,
      readFileSync(frameworkFile('packages/one-v3/src/build/ios/iosAppShell.ts'), 'utf8'),
    ]),
  )
  for (const file of [
    ...[icon, ...Object.values(alternates ?? {})].flatMap((item) => [
      item.source,
      item.dark?.source,
      item.tinted?.source,
    ]),
    splash?.source,
    splash?.dark?.source,
    splash?.backgroundImage,
    splash?.dark?.backgroundImage,
  ])
    if (file) key.update(file).update(readFileSync(resolve(root, file)))
  if (customCatalog) hashDirectory(key, customCatalog)
  return key.digest('hex')
}

const runAssetTool = promisify(execFile)

export async function buildIOSArtwork({
  app,
  root,
  bundle,
  output,
  sdk,
  deploymentTarget,
  toolchainKey,
  imageTool,
}: {
  app?: NativeAppManifest
  root: string
  bundle: string
  output: string
  sdk: 'iphoneos' | 'iphonesimulator'
  deploymentTarget: string
  toolchainKey: string
  imageTool?: string
}) {
  const ios = app?.ios
  // an app without its own icon shows the One ball; store archives refuse it by name
  const primary = app?.icon ? 'AppIcon' : 'OneIcon'
  const icon: NonNullable<NativeAppManifest['icon']> = app?.icon ?? {
    source: frameworkFile('packages/one-v3/src/build/one-icon.png'),
    backgroundColor: '#ffffff',
  }
  const alternates = app?.alternateIcons
  const splash = app?.splash
  const accent = ios?.accentColor
  const customCatalog = ios?.assetCatalog && resolve(root, ios.assetCatalog)
  const cache = join(output, 'app-shell-assets')
  const partial = join(cache, 'Info.json')
  const storyboardFile = join(cache, 'LaunchScreen.storyboard')
  const devices = [
    '--target-device',
    'iphone',
    ...(ios?.tablet ? ['--target-device', 'ipad'] : []),
  ]
  const imageSource =
    imageTool ?? frameworkFile('packages/one-v3/src/build/ios/ios-app-image.swift')
  const assetKey = createHash('sha256')
    .update(JSON.stringify([toolchainKey, sdk, deploymentTarget, devices]))
    .update(iosAppShellKey(app, root))
    .update(readFileSync(imageSource))
    .digest('hex')
  await installShellStep(bundle, cache, assetKey, async (staging) => {
    const catalog = join(cache, 'Images.xcassets')
    rmSync(catalog, { recursive: true, force: true })
    rmSync(storyboardFile, { force: true })
    writeFileSync(partial, '{}')
    if (customCatalog) cpSync(customCatalog, catalog, { recursive: true })
    else writeAsset(catalog, {})

    const compiler = imageTool ?? join(cache, 'prepare-image')
    if (!imageTool) {
      const compilerKey = createHash('sha256')
        .update(toolchainKey)
        .update(readFileSync(imageSource))
        .digest('hex')
      const compilerReceipt = compiler + '.key'
      if (
        !existsSync(compiler) ||
        !existsSync(compilerReceipt) ||
        readFileSync(compilerReceipt, 'utf8') !== compilerKey
      ) {
        compileIOSAppImageTool(compiler)
        writeFileSync(compilerReceipt, compilerKey)
      }
    }

    for (const [name, config] of Object.entries({ [primary]: icon, ...alternates })) {
      if (!config) continue
      if (!/^[a-z][a-z0-9_-]*$/i.test(name)) throw new Error(`invalid icon name ${name}`)
      const directory = join(catalog, `${name}.appiconset`)
      if (existsSync(directory)) throw new Error(`asset catalog already contains ${name}`)
      mkdirSync(directory, { recursive: true })
      if (app?.icon && alternates) {
        const preview = appIconPreviewName(name === 'AppIcon' ? undefined : name)
        const images = join(catalog, `${preview}.imageset`)
        if (existsSync(images))
          throw new Error(`asset catalog already contains ${preview}`)
        mkdirSync(images, { recursive: true })
        execFileSync(
          compiler,
          [
            resolve(root, config.source),
            join(images, 'preview'),
            'preview',
            config.backgroundColor,
            '64',
          ],
          { windowsHide: true },
        )
        writeAsset(images, {
          images: [1, 2, 3].map((scale) => ({
            filename: scale === 1 ? 'preview.png' : `preview@${scale}x.png`,
            idiom: 'universal',
            scale: `${scale}x`,
          })),
        })
      }
      if (!config.dark && !config.tinted) {
        const sizes = [
          ...[20, 29, 40, 60].flatMap((points) =>
            [2, 3].map((scale) => ({ idiom: 'iphone', points, scale })),
          ),
          ...(ios?.tablet
            ? [
                ...[20, 29, 40, 76].flatMap((points) =>
                  [1, 2].map((scale) => ({ idiom: 'ipad', points, scale })),
                ),
                { idiom: 'ipad', points: 83.5, scale: 2 },
              ]
            : []),
          { idiom: 'ios-marketing', points: 1024, scale: 1 },
        ]
        const rendered = new Set<number>()
        const images = sizes.map(({ idiom, points, scale }) => {
          const pixels = points * scale
          const file = `icon-${pixels}`
          if (!rendered.has(pixels)) {
            execFileSync(
              compiler,
              [
                resolve(root, config.source),
                join(directory, file),
                'icon',
                config.backgroundColor,
                String(pixels),
              ],
              { windowsHide: true },
            )
            rendered.add(pixels)
          }
          return {
            idiom,
            scale: `${scale}x`,
            size: `${points}x${points}`,
            filename: file + '.png',
          }
        })
        writeAsset(directory, { images })
        continue
      }
      const images = [
        { mode: 'icon', from: config.source, color: config.backgroundColor },
        ...(config.dark
          ? [
              {
                mode: 'dark',
                from: config.dark.source ?? config.source,
                color: config.dark.backgroundColor,
              },
            ]
          : []),
        ...(config.tinted
          ? [
              {
                mode: 'tinted',
                from: config.tinted.source ?? config.source,
                color: config.tinted.backgroundColor ?? '#000000',
              },
            ]
          : []),
      ].map(({ mode, from, color }) => {
        execFileSync(
          compiler,
          [resolve(root, from), join(directory, mode), mode, color ?? '', '1024'],
          { windowsHide: true },
        )
        return {
          idiom: 'universal',
          platform: 'ios',
          size: '1024x1024',
          filename: mode + '.png',
          ...(mode === 'icon'
            ? {}
            : { appearances: [{ appearance: 'luminosity', value: mode }] }),
        }
      })
      writeAsset(directory, { images })
    }
    if (accent)
      writeAsset(join(catalog, 'AccentColor.colorset'), {
        colors: colorSet(accent.light, accent.dark),
      })
    if (splash) {
      const cover = splash.resizeMode === 'cover'
      const width = splash.width ?? DEFAULT_LAUNCH_SCREEN_WIDTH
      function imageSet(
        name: string,
        light: string,
        dark: string | undefined,
        resize: 'contain' | 'cover' | 'background',
      ) {
        const directory = join(catalog, name + '.imageset')
        if (existsSync(directory))
          throw new Error(`asset catalog already contains ${name}`)
        mkdirSync(directory, { recursive: true })
        const images = []
        let size = ''
        for (const { source, appearance } of [
          { source: light, appearance: 'light' },
          { source: dark, appearance: 'dark' },
        ]) {
          if (!source) continue
          const appearances =
            appearance === 'dark'
              ? { appearances: [{ appearance: 'luminosity', value: 'dark' }] }
              : {}
          // the catalog stores a jpeg as it is, a tenth the size of its pixels
          if (resize === 'background' && /\.jpe?g$/i.test(source)) {
            const filename = appearance + '.jpg'
            copyFileSync(resolve(root, source), join(directory, filename))
            images.push({ idiom: 'universal', filename, scale: '1x', ...appearances })
            continue
          }
          const dimensions = execFileSync(
            compiler,
            [
              resolve(root, source),
              join(directory, appearance),
              resize === 'contain' ? resize : 'cover',
              appearance === 'dark' ? darkColor : lightColor,
              String(resize === 'contain' ? width : 0),
            ],
            { encoding: 'utf8', windowsHide: true },
          ).trim()
          if (appearance === 'light') size = dimensions
          for (const scale of resize === 'contain' ? [1, 2, 3] : [1]) {
            images.push({
              idiom: 'universal',
              filename: appearance + (scale === 1 ? '' : `@${scale}x`) + '.png',
              scale: `${scale}x`,
              ...appearances,
            })
          }
        }
        writeAsset(directory, { images })
        return size.split(' ').map(Number)
      }
      const lightColor = splash.backgroundColor
      const darkColor = splash.dark?.backgroundColor ?? lightColor
      const [artWidth, artHeight] = imageSet(
        'Splash',
        splash.source,
        splash.dark?.source,
        cover ? 'cover' : 'contain',
      )
      if (splash.backgroundImage)
        imageSet(
          'SplashBackgroundImage',
          splash.backgroundImage,
          splash.dark?.backgroundImage,
          'background',
        )
      writeAsset(join(catalog, 'SplashBackground.colorset'), {
        colors: colorSet(splash.backgroundColor, splash.dark?.backgroundColor),
      })
      writeFileSync(
        storyboardFile,
        launchStoryboard(artWidth, artHeight, cover, Boolean(splash.backgroundImage)),
      )
    }

    const partialPlist = join(cache, 'actool.plist')
    // runner-toolchain-platform: darwin
    await runAssetTool(
      'xcrun',
      [
        '--sdk',
        sdk,
        'actool',
        '--compile',
        staging,
        '--platform',
        sdk,
        '--minimum-deployment-target',
        deploymentTarget,
        ...devices,
        '--app-icon',
        primary,
        ...Object.keys(alternates ?? {}).flatMap((name) => [
          '--alternate-app-icon',
          name,
        ]),
        ...(accent ? ['--accent-color', 'AccentColor'] : []),
        '--output-partial-info-plist',
        partialPlist,
        catalog,
      ],
      { windowsHide: true },
    )
    writeFileSync(
      partial,
      // runner-toolchain-platform: darwin
      execFileSync('plutil', ['-convert', 'json', '-o', '-', partialPlist], {
        windowsHide: true,
      }),
    )
  })

  const storyboard = splash ? readFileSync(storyboardFile) : ''
  const storyboardKey = createHash('sha256')
    .update(toolchainKey)
    .update(sdk)
    .update(deploymentTarget)
    .update(JSON.stringify(devices))
    .update(storyboard)
    .digest('hex')
  await installShellStep(
    bundle,
    join(output, 'app-shell-storyboard'),
    storyboardKey,
    async (staging) => {
      if (!splash) return
      // runner-toolchain-platform: darwin
      await runAssetTool(
        'xcrun',
        [
          '--sdk',
          sdk,
          'ibtool',
          '--compile',
          join(staging, 'LaunchScreen.storyboardc'),
          '--minimum-deployment-target',
          deploymentTarget,
          ...devices,
          storyboardFile,
        ],
        { windowsHide: true },
      )
    },
  )

  const assetInfo: Plist = JSON.parse(readFileSync(partial, 'utf8'))
  return { assetInfo, launchScreen: Boolean(splash) }
}

export function installIOSAppResources({
  app,
  expoFonts,
  root,
  bundle,
  output,
  sdk,
}: {
  app?: NativeAppManifest
  expoFonts: string[]
  root: string
  bundle: string
  output: string
  sdk: 'iphoneos' | 'iphonesimulator'
}) {
  const ios = app?.ios
  const fonts: [string, string][] = (app?.fonts ?? []).map((file) => [
    resolve(root, file),
    basename(file),
  ])
  const resources: [string, string][] = (ios?.resources ?? []).map((file) => [
    resolve(root, file),
    basename(file),
  ])
  if (ios?.googleServicesFile)
    resources.push([resolve(root, ios.googleServicesFile), 'GoogleService-Info.plist'])
  // the app's Bun trusts only NODE_EXTRA_CA_CERTS, so a simulator build carries
  // the CA its build machine trusts and reaches that machine's local https stack
  // from any launch. device builds never carry it.
  const extraCA = process.env.NODE_EXTRA_CA_CERTS
  if (sdk === 'iphonesimulator' && extraCA) {
    if (!existsSync(extraCA))
      throw new Error(`NODE_EXTRA_CA_CERTS names a missing file: ${extraCA}`)
    resources.push([resolve(extraCA), 'OneExtraCACerts.pem'])
  }
  for (const [index, source] of expoFonts.entries())
    fonts.push([source, join('PeachAppFonts', String(index), basename(source))])
  const names = new Set([
    'info.plist',
    'assets.car',
    'launchscreen.storyboardc',
    '_codesignature',
    'app.js',
    'host.js',
    'peachcorehost',
    'frameworks',
    'plugins',
    'metadata.appintents',
  ])
  if (expoFonts.length) names.add('peachappfonts')
  for (const [, file] of [...fonts, ...resources]) {
    if (names.has(file.toLowerCase()))
      throw new Error(`duplicate or reserved native.app resource name ${file}`)
    names.add(file.toLowerCase())
  }
  const fontFiles = fonts.map(([, file]) => file)
  const fontRoots = new Set(fontFiles.map((file) => file.split('/')[0]!.toLowerCase()))
  const resourceNames = new Set(resources.map(([, file]) => file.toLowerCase()))
  installShellFiles(bundle, join(output, 'app-shell-resources'), resources, fontRoots)
  installShellFiles(bundle, join(output, 'app-shell-fonts'), fonts, resourceNames)
  return fontFiles
}

function installShellFiles(
  bundle: string,
  cache: string,
  inputs: [string, string][],
  retainedFiles: ReadonlySet<string>,
) {
  const files = inputs.flatMap(([source, name]) =>
    statSync(source).isDirectory()
      ? fileNames(source).map((file) => ({
          name: join(name, file),
          contents: readFileSync(join(source, file)),
        }))
      : [{ name, contents: readFileSync(source) }],
  )
  const key = createHash('sha256')
  for (const { name, contents } of files) {
    key.update(JSON.stringify([name, contents.byteLength])).update(contents)
  }
  installShellStep(
    bundle,
    cache,
    key.digest('hex'),
    (staging) => {
      for (const { name, contents } of files) {
        const path = join(staging, name)
        mkdirSync(dirname(path), { recursive: true })
        writeFileSync(path, contents)
      }
    },
    retainedFiles,
  )
}

function fileNames(directory: string) {
  return readdirSync(directory, { recursive: true, withFileTypes: true })
    .filter((entry) => !entry.isDirectory())
    .map((entry) => relative(directory, join(entry.parentPath, entry.name)))
    .sort()
}

function hashDirectory(
  hash: ReturnType<typeof createHash>,
  directory: string,
  preserveLinks = false,
) {
  for (const file of fileNames(directory)) {
    const path = join(directory, file)
    const link = preserveLinks && lstatSync(path).isSymbolicLink()
    const contents = link ? Buffer.from(readlinkSync(path)) : readFileSync(path)
    hash.update(JSON.stringify([file, link, contents.byteLength])).update(contents)
  }
}

type SigningFile = { identity: string; digest: string }
type IOSAppLink = { key: string; imageUUID: string }
type SigningReceipt = {
  key: string
  files: Record<string, SigningFile>
  linkedDigest?: string
  link?: IOSAppLink
}

function signingFile(path: string, cached?: SigningFile): SigningFile {
  const stat = lstatSync(path, { bigint: true })
  const identity = [stat.dev, stat.ino, stat.size, stat.mtimeNs, stat.ctimeNs].join(':')
  if (cached?.identity === identity) return cached
  const digest = createHash('sha256')
    .update(stat.isSymbolicLink() ? readlinkSync(path) : readFileSync(path))
    .digest('hex')
  return { identity, digest }
}

export function iosAppDebugFiles(output: string, imageUUID: string) {
  return {
    maps: join(output, `OneJavaScriptSourceMaps-${imageUUID}.json`),
    symbols: join(output, `OneNativeSymbols-${imageUUID}.dSYM`),
  }
}

// saves a linked binary's symbols under its image uuid, then strips the binary
export function saveIOSSymbols(binary: string, output: string) {
  const dsym = binary + '.dSYM'
  const uuids = (path: string) =>
    // runner-toolchain-platform: darwin
    execFileSync('xcrun', ['dwarfdump', '--uuid', path], { encoding: 'utf8' })
      .match(/^UUID: [A-F0-9-]+ \(\w+\)/gm)
      ?.sort()
      .join('\n')
  const image = uuids(binary)
  const uuid = image?.match(/^UUID: ([A-F0-9-]+) \(arm64\)$/m)?.[1]
  const matches = () => existsSync(dsym) && uuids(dsym) === image
  // swiftc writes the dSYM itself, since it deletes the objects dsymutil would read
  if (!matches()) {
    rmSync(dsym, { recursive: true, force: true })
    // runner-toolchain-platform: darwin
    execFileSync('xcrun', ['dsymutil', binary, '-o', dsym], { stdio: 'inherit' })
  }
  if (!uuid || !matches()) throw new Error(`${basename(binary)} does not match its dSYM`)
  const { symbols } = iosAppDebugFiles(output, uuid)
  rmSync(symbols, { recursive: true, force: true })
  renameSync(dsym, symbols)
  // runner-toolchain-platform: darwin
  execFileSync('xcrun', ['strip', '-S', '-x', binary], { stdio: 'inherit' })
  return uuid
}

// every simulator link has an image uuid of its own and leaves some 60 MB here. a profile
// needs only the builds that may still run, so this keeps the given one and the four newest others
export function pruneIOSAppDebugFiles(output: string, imageUUID: string) {
  const older = readdirSync(output)
    .flatMap(
      (name) => /^OneJavaScriptSourceMaps-([A-F0-9-]{36})\.json$/.exec(name)?.[1] ?? [],
    )
    .filter((uuid) => uuid !== imageUUID)
    .map((uuid) => iosAppDebugFiles(output, uuid))
    .sort((a, b) => statSync(b.maps).mtimeMs - statSync(a.maps).mtimeMs)
    .slice(4)
  for (const { maps, symbols } of older) {
    rmSync(symbols, { recursive: true, force: true })
    rmSync(maps, { force: true })
  }
}

function appSigningReceipt(output: string): SigningReceipt | undefined {
  const receipt = join(output, 'app-shell-signing.json')
  if (existsSync(receipt)) return JSON.parse(readFileSync(receipt, 'utf8'))
}

export function hasIOSAppLink(
  bundle: string,
  output: string,
  binary: string,
  key: string,
) {
  const previous = appSigningReceipt(output)
  if (previous?.link?.key !== key) return false
  const { maps, symbols } = iosAppDebugFiles(output, previous.link.imageUUID)
  const executable = previous.files['bundle/' + relative(bundle, binary)]
  return (
    executable &&
    existsSync(maps) &&
    existsSync(join(symbols, 'Contents/Resources/DWARF', basename(binary))) &&
    existsSync(binary) &&
    signingFile(binary, executable).digest === executable.digest
  )
}

export function signIOSApp({
  bundle,
  output,
  binary,
  linkedBinary,
  link,
  entitlements,
  simulatorIdentity,
}: {
  bundle: string
  output: string
  binary: string
  linkedBinary?: string
  link?: IOSAppLink
  entitlements?: string
  simulatorIdentity?: string
}) {
  const receipt = join(output, 'app-shell-signing.json')
  const previous = appSigningReceipt(output)
  const linkedDigest = linkedBinary
    ? signingFile(linkedBinary).digest
    : previous?.linkedDigest
  if (linkedBinary) {
    // keep the signed executable when the linker emits identical bytes.
    const name = simulatorIdentity ? 'executable' : 'bundle/' + relative(bundle, binary)
    const installed = previous?.files[name]
    if (
      previous?.linkedDigest === linkedDigest &&
      installed &&
      existsSync(binary) &&
      signingFile(binary, installed).digest === installed.digest
    ) {
      rmSync(linkedBinary)
    } else {
      renameSync(linkedBinary, binary)
    }
  }
  const inputs = (prior?: SigningReceipt) => {
    const hash = createHash('sha256')
    const files: Record<string, SigningFile> = {}
    const add = (name: string, path: string) => {
      const file = signingFile(path, prior?.files[name])
      files[name] = file
      hash.update(name).update('\0').update(file.digest)
    }
    if (simulatorIdentity) {
      hash.update(simulatorIdentity)
      add('executable', binary)
    } else {
      if (entitlements) add('entitlements', entitlements)
      for (const file of fileNames(bundle)) add('bundle/' + file, join(bundle, file))
    }
    return {
      key: hash.digest('hex'),
      files,
      linkedDigest,
      link: linkedBinary ? link : prior?.link,
    }
  }
  const unsigned = inputs(previous)
  if (previous?.key === unsigned.key) {
    if (
      previous.linkedDigest !== linkedDigest ||
      previous.link?.key !== unsigned.link?.key ||
      previous.link?.imageUUID !== unsigned.link?.imageUUID
    )
      writeFileSync(receipt, JSON.stringify(unsigned))
    return
  }
  if (simulatorIdentity) {
    // simulator development leaves the cached engine framework alone.
    const executable = join(output, 'react-dev-executable')
    rmSync(join(bundle, '_CodeSignature'), { recursive: true, force: true })
    renameSync(binary, executable)
    try {
      // runner-toolchain-platform: darwin
      execFileSync('codesign', ['-f', '-s', '-', '-i', simulatorIdentity, executable], {
        windowsHide: true,
      })
    } finally {
      renameSync(executable, binary)
    }
  } else {
    // runner-toolchain-platform: darwin
    execFileSync(
      'codesign',
      [
        '-f',
        '-s',
        '-',
        ...(entitlements
          ? ['--entitlements', entitlements, '--generate-entitlement-der']
          : []),
        bundle,
      ],
      { windowsHide: true },
    )
  }
  writeFileSync(receipt, JSON.stringify(inputs(unsigned)))
}
