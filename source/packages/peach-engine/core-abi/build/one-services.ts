import { execFileSync, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  constants,
  copyFileSync,
  cpSync,
  existsSync,
  mkdirSync,
  readFileSync,
  readdirSync,
  realpathSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { basename, dirname, join, relative } from 'node:path'
import { fileURLToPath } from 'node:url'
import { jsonArray, jsonRecord, jsonString } from '@one/native-engine/json'
import { oneSpecFiles } from '../../../one-native-engine/src/nitroInputs'
import {
  oneLinkSet,
  oneLinkSetFile,
  oneNativeSources,
  oneServices,
} from '../../../one-native-engine/src/serviceGraph'
import { isAppleRuntimeGroupInputs, type AppleRuntimeGroupInputs } from '../apple/runtime'
import {
  nitroBuildInputs,
  nitroPromiseReceiverPatch,
  nitroSwiftInputs,
} from '../native/nitro-build'
import {
  oneSwiftHostDependencies,
  swiftPackageSources,
  swiftPackagesBridge,
} from '../native/one-service-inputs'
import {
  deferAppleSignInButton,
  deferAppleSignInStyle,
  deferredNitroSources,
  partitionSwiftNitroRegistrations,
  partitionSwiftServiceFactories,
  staticDeferredServiceRegistry,
} from './deferred-nitro'
import {
  partitionIOSSwiftDeclarations,
  partitionIOSSwiftSlots,
  partitionIOSSwiftStyle,
} from './ios-swift-style-parts'
import { dependencyPaths, hashTree, storedModule } from './store'
import { swiftControls } from './swift-controls'
import { portablePath, relocate, swiftModule, type SwiftToolchain } from './swift-module'
import { swiftUIControls } from './swiftui-controls'

const here = dirname(fileURLToPath(import.meta.url))
const ios = join(here, '../ios')
// the engine headers PeachSwiftUIControls.h expects its includer to bring first, with
// every header they include, staged under engine/ in their engine layout so link
// group sources compile without the checkout
const engine = join(here, '../..')
const swiftUIRecordHeaders = (() => {
  const headers = new Set<string>()
  const visit = (header: string) => {
    if (headers.has(header)) return
    headers.add(header)
    const text = readFileSync(join(engine, header), 'utf8')
    for (const [, include] of text.matchAll(/^#include "([^"]+)"/gm))
      visit(relative(engine, join(engine, dirname(header), include!)))
  }
  visit('core-abi/ios/PeachContainer.h')
  visit('native/core/containers/swift_ui_record.h')
  return [...headers]
})()
const swiftUIControlsPrelude =
  '#include "engine/core-abi/ios/PeachContainer.h"\n' +
  '#include "engine/native/core/containers/swift_ui_record.h"\n'
// backport https://github.com/margelo/nitro/pull/1469 and its reference lifetime fixes
const nitroCachePatch = join(here, '../native/nitro-0.37.1-jsi-cache.patch')
// Nitro packages include these as <one/...>
const oneHeaders = join(here, '../native/jsi/one')
const hostHeaders = [
  'PeachSwiftBridge.h',
  'PeachReactViewController.h',
  'PeachImageEncoding.h',
  'PeachNativeHandles.h',
  'PeachSwiftUILink.h',
]
const hostControlsSources = [
  'PeachAlertPresentation.swift',
  'PeachLeafMeasure.swift',
  'PeachMenuRecord.swift',
  'PeachPopoverPresentation.swift',
  'PeachZoomTransition.swift',
].map((name) => join(ios, name))
const deferredAppleSignInFramework = 'OneAppleSignIn'
const deferredAccountServicesFramework = 'OneAccountServices'
const deferredPhotoServicesFramework = 'OnePhotoServices'
const appleAccountServices = ['OneAppleAuth', 'OneBrowser']
const photoServices = ['OneImagePicker', 'OnePhotoLibrary']
const deferredAudioFramework = 'OneAudioService'
const deferredSpeechFramework = 'OneSpeechService'
const audioAndSpeechPartitions = [
  { framework: deferredAudioFramework, names: ['OneAudio'] },
  { framework: deferredSpeechFramework, names: ['OneSpeech'] },
]
const audioAndSpeechSDKFrameworks = new Set(['MediaPlayer', 'MediaToolbox', 'Speech'])
const groupConditions = new Map(
  Object.keys(oneLinkSet.groups).map((group) => [
    'ONE_GROUP_' + group.toUpperCase(),
    group,
  ]),
)

function swiftGroup(path: string) {
  const text = readFileSync(path, 'utf8').replace(/^(?:(?:\/\/[^\n]*)?\n)*/, '')
  return /^#if (ONE_GROUP_\w+)\s*\n/.exec(text)?.[1]
}
// the module compiles against its own copy of these, so no checkout's node_modules enters an object
const appleSources = ['schema.json', 'ios', 'cpp', 'nitrogen']
const packages = [
  'react-native-nitro-modules',
  'react-native/package.json',
  'react-native/React',
  'react-native/ReactCommon',
  'react-native/Libraries/Text/TextInput',
  'react-native/Libraries/Image',
  'react-native/ReactApple/Libraries/RCTFoundation/RCTDeprecation/Exported',
]
const controls = [
  'OneNativeAccessibility',
  'OneNativeAnimation',
  'OneNativeAnimators',
  'OneNativeArrangementView',
  'OneNativeAsyncAction',
  'OneNativeBlurEffectView',
  'OneNativeCameraView',
  'OneNativeComposition',
  'OneNativeContainerSlotView',
  'OneNativeControlled',
  'OneNativeDragBinding',
  'OneNativeHostingController',
  'OneNativePictureInPicture',
  'OneNativeSlot',
  'OneNativeStyle',
  'OneNativeSwitchView',
  'OneNativeSystemDatePickerView',
  'OneNativeSystemColorPickerView',
  'OneNativeSystemSliderView',
  'OneNativeSyncState',
  'OneNavigationTransitions',
  'OneZoomSources',
  'OneSwiftHostView',
  'OneNativeRemoteImage',
  'SDKViews/OneNativeViewsTable',
]

function objectReceipt(
  depRoot: string,
  depFile: string,
  readRoot: string,
  extra: string,
) {
  if (!existsSync(depFile)) return ''
  const hash = createHash('sha256').update(extra)
  for (const path of dependencyPaths(depFile)) {
    if (!path.startsWith(depRoot + '/')) {
      hash.update(path)
      continue
    }
    const file = path.slice(depRoot.length + 1)
    const read = join(readRoot, file)
    if (!existsSync(read)) return ''
    hash.update(file).update('\0').update(readFileSync(read))
  }
  return hash.digest('hex')
}

export function oneServiceSpecFiles() {
  return oneSpecFiles(oneServices().map(({ spec }) => spec))
}

export async function oneServicesModule(
  toolchain: SwiftToolchain & { compiler: string[]; version: string },
  slots: number,
  repo: string,
  services: string[],
  linkedGroups: readonly string[] | undefined,
  includeReactNative: boolean,
  deferAppleSignIn: boolean,
  deferPhotoServices: boolean,
  partitionServices = false,
  deferSwiftUI = false,
) {
  const deferAudioAndSpeech =
    !includeReactNative && (toolchain.optimizeSwift || partitionServices)
  const require = createRequire(
    includeReactNative ? join(repo, 'package.json') : import.meta.url,
  )
  const packageInputs = [
    ...appleSources.map((path) => ({
      path: 'one/' + path,
      source: join(oneNativeSources.apple, path),
    })),
    ...readdirSync(oneNativeSources.cpp)
      .sort()
      .map((file) => ({
        path: join('one/cpp', file),
        source: join(oneNativeSources.cpp, file),
      })),
    ...[...oneServiceSpecFiles()].map((source) => ({
      path: join('one/src/platform', relative(oneNativeSources.platform, source)),
      source,
    })),
    ...packages.map((path) => {
      const [name, ...parts] = path.split('/')
      return {
        path,
        source: join(dirname(require.resolve(name + '/package.json')), ...parts),
      }
    }),
  ]
  const swiftVersion = spawnSync(
    'xcrun',
    ['--sdk', toolchain.sdk, 'swiftc', '--version'],
    { encoding: 'utf8' },
  )
  if (swiftVersion.status !== 0) throw new Error(swiftVersion.stderr)
  const hash = createHash('sha256')
    .update(
      JSON.stringify([
        toolchain.compiler.map((arg) => arg.replaceAll(toolchain.sdkPath, '<sdk>')),
        toolchain.version.split('\n')[0] ?? toolchain.version,
        swiftVersion.stdout.split('\n')[0] ?? swiftVersion.stdout,
        toolchain.target,
        toolchain.optimizeSwift,
        toolchain.debugLines,
        services,
        linkedGroups,
        includeReactNative,
        deferAppleSignIn,
        deferPhotoServices,
        partitionServices,
        deferSwiftUI,
      ]),
    )
    .update(readFileSync(join(toolchain.sdkPath, 'SDKSettings.json')))
    .update(readFileSync(createRequire(import.meta.url).resolve('nitrogen/package.json')))
  for (const file of [
    fileURLToPath(import.meta.url),
    join(here, '../native/nitro-build.ts'),
    nitroPromiseReceiverPatch,
    nitroCachePatch,
    join(here, '../../../one-native-engine/src/serviceGraph.ts'),
    oneLinkSetFile,
    join(here, '../native/one-service-inputs.ts'),
    join(here, '../../../one-native-engine/src/nitroInputs.ts'),
    join(here, 'swift-module.ts'),
    join(here, 'swift-controls.ts'),
    join(here, 'swift-incremental.ts'),
    join(here, 'deferred-nitro.ts'),
    join(here, 'ios-swift-style-parts.ts'),
    join(here, 'swiftui-controls.ts'),
    join(here, '../../../peach-globals/build/swift-source-mask.ts'),
    join(here, '../../../peach-globals/build/one-swift-ui-controls.ts'),
    join(here, '../../../one-runtime/src/ios/swift-ui-record.ts'),
    ...hostHeaders.map((header) => join(ios, header)),
    ...swiftUIRecordHeaders.map((header) => join(engine, header)),
    join(oneHeaders, 'IJavaScriptCore.hpp'),
    ...hostControlsSources,
    join(ios, 'PeachNativeHandleTable.swift'),
    join(ios, 'OneV3Updates.swift'),
  ])
    hash.update(basename(file)).update(readFileSync(file))
  // standalone compiles the generated glue, so Fabric-only edits cannot invalidate it.
  const standaloneControls = includeReactNative
    ? undefined
    : swiftUIControls(oneNativeSources.apple)
  if (standaloneControls)
    hash.update(standaloneControls.header.replaceAll(oneNativeSources.apple, ''))
  for (const { path, source } of packageInputs) {
    hash.update(path)
    if (statSync(source).isFile()) hash.update(readFileSync(source))
    else if (standaloneControls && path === 'one/ios')
      hashTree(
        hash,
        source,
        (file) => !/^Generated\/OneNative\w+ComponentView\.(h|mm)$/.test(file),
      )
    else if (path === 'react-native/ReactCommon')
      hashTree(
        hash,
        source,
        (file) =>
          /\.(?:h|hpp|inl)$/.test(file) ||
          file === 'jsi/jsi/jsi.cpp' ||
          file ===
            'runtimeexecutor/platform/ios/ReactCommon/RuntimeExecutorSyncUIThreadUtils.mm',
      )
    else hashTree(hash, source)
  }
  const module = await storedModule(
    'one-services-' +
      toolchain.sdk +
      (toolchain.debugLines ? '-lines' : '') +
      (toolchain.optimizeSwift ? '' : '-onone'),
    hash.digest('hex').slice(0, 16),
    [
      'objects',
      'deferredAppleSignInObjects',
      'deferredAccountServiceObjects',
      'deferredPhotoServiceObjects',
      'deferredAudioObjects',
      'deferredSpeechObjects',
      'deferredSwiftUIObjects',
      'flags',
      'swiftFlags',
      'nativeFlags',
      'linkFlags',
      'headers',
      'serviceLinkInputs',
      'groupLinkInputs',
    ],
    async (directory, _previous, previousSiblings) => {
      const recent = previousSiblings.slice(0, 8)
      const selection = Object.entries(oneLinkSet.groups)
        .filter(([group]) => !linkedGroups || linkedGroups.includes(group))
        .map(([group, { frameworks }]) => ({
          group,
          frameworks: frameworks.filter(
            (name) => !deferAudioAndSpeech || !audioAndSpeechSDKFrameworks.has(name),
          ),
        }))
      const groups = selection
        .filter(({ group }) => !deferPhotoServices || group !== 'photos')
        .map(({ group }) => 'ONE_GROUP_' + group.toUpperCase())
      const hasWeb = groups.includes('ONE_GROUP_WEB')
      const webHeaders = hasWeb ? ['-include', 'WebKit/WebKit.h'] : []
      const frameworks = [
        ...new Set(
          selection
            .filter(
              ({ group }) =>
                !(deferPhotoServices && group === 'photos') &&
                !(deferAppleSignIn && group === 'account'),
            )
            .flatMap(({ frameworks }) => frameworks),
        ),
      ]
      for (const { path, source } of packageInputs) {
        const target = join(directory, 'node_modules', path)
        mkdirSync(dirname(target), { recursive: true })
        cpSync(realpathSync(source), target, {
          recursive: true,
          mode: constants.COPYFILE_FICLONE,
        })
      }
      execFileSync(
        'patch',
        ['--silent', '--batch', '--forward', '--fuzz=0', '-p1', '-i', nitroCachePatch],
        {
          cwd: join(directory, 'node_modules/react-native-nitro-modules'),
          stdio: 'inherit',
        },
      )
      const host = join(directory, 'host')
      mkdirSync(host, { recursive: true })
      for (const header of hostHeaders)
        copyFileSync(join(ios, header), join(host, header))
      for (const header of swiftUIRecordHeaders) {
        const target = join(directory, 'engine', header)
        mkdirSync(dirname(target), { recursive: true })
        copyFileSync(join(engine, header), target)
      }
      cpSync(oneHeaders, join(directory, 'nitro-include/one'), { recursive: true })
      const staged = {
        apple: join(directory, 'node_modules/one'),
        cpp: join(directory, 'node_modules/one/cpp'),
        platform: join(directory, 'node_modules/one/src/platform'),
      }
      const nitro = nitroBuildInputs(
        directory,
        directory,
        'ios',
        services,
        staged,
        includeReactNative,
        partitionServices,
      )
      const updatesLauncher = join(host, 'OneV3Updates.swift')
      copyFileSync(join(ios, 'OneV3Updates.swift'), updatesLauncher)
      const inputs = nitroSwiftInputs(
        directory,
        directory,
        services,
        toolchain.sdk,
        staged,
        updatesLauncher,
        includeReactNative,
      )
      const generatedNitro = dirname(inputs.bridgeHeader)
      const registration = join(generatedNitro, 'PeachOneControlsAutolinking.mm')
      const generatedAutolinking = join(
        generatedNitro,
        'PeachOneControlsAutolinking.swift',
      )
      const autolinking = join(host, basename(generatedAutolinking))
      // a restarted module build can reuse the untouched nitrogen output.
      const swiftSources = inputs.swiftSources.map((source) => {
        if (source !== generatedAutolinking) return source
        copyFileSync(source, autolinking)
        return autolinking
      })
      const servicePartitions = [
        ...(deferAppleSignIn
          ? [{ framework: deferredAccountServicesFramework, names: appleAccountServices }]
          : []),
        ...(deferPhotoServices || partitionServices
          ? [{ framework: deferredPhotoServicesFramework, names: photoServices }]
          : []),
      ]
      if (deferAudioAndSpeech) servicePartitions.push(...audioAndSpeechPartitions)
      const swiftPartitions = new Map<string, string[]>()
      const serviceFactories = new Map<string, string>()
      const deferredServices = new Set<string>()
      const runtimeDeferredServices = new Map<
        string,
        { service: string; framework: string; registry: string }
      >()
      let registry = registration
      const partitions = partitionServices
        ? servicePartitions.flatMap(({ framework, names }) =>
            names.map((name) => ({ framework, names: [name] })),
          )
        : servicePartitions
      for (const { framework, names } of partitions) {
        const selected = names.filter(
          (name) => services.includes(name) && !(name in inputs.unavailable),
        )
        if (!selected.length) continue
        for (const name of selected) deferredServices.add(name)
        const isolate = partitionServices ? selected[0] : undefined
        const partition = framework + (isolate ?? '')
        const factory = deferredNitroSources(directory, 'PeachOneControls', registry, {
          framework,
          services: selected,
          isolate,
        })
        if (!factory) throw new Error('missing native factories for ' + framework)
        if (isolate)
          runtimeDeferredServices.set(partition, {
            service: isolate,
            framework,
            registry: factory.registry,
          })
        else registry = factory.registry
        serviceFactories.set(partition, factory.factory)
        const swift = inputs.swiftSources.filter((path) =>
          selected.some((name) => basename(path) === 'Hybrid' + name + '.swift'),
        )
        if (framework === deferredAudioFramework) {
          const shared = new Set(
            [...inputs.serviceSources]
              .filter(([name]) => !selected.includes(name))
              .flatMap(([, sources]) => sources.swift),
          )
          for (const path of inputs.serviceSources.get('OneAudio')!.swift)
            if (
              !shared.has(path) &&
              !swift.includes(path) &&
              basename(path) !== 'OneNativeError.swift'
            )
              swift.push(path)
        }
        if (deferPhotoServices && framework === deferredPhotoServicesFramework) {
          for (const path of swift) {
            const source = readFileSync(path, 'utf8')
            writeFileSync(
              path,
              source.replace(/^#if ONE_GROUP_PHOTOS\n/, '').replace(/\n#endif\s*$/, '\n'),
            )
          }
        }
        swiftPartitions.set(partition, [
          partitionSwiftServiceFactories(autolinking, partition, selected),
          ...swift,
        ])
      }
      const staticServices = partitionServices
        ? partitionSwiftNitroRegistrations(
            directory,
            'PeachOneControls',
            autolinking,
            [...inputs.serviceSources.keys()].filter(
              (name) => !deferredServices.has(name),
            ),
          )
        : new Map<string, { swift: string; native: string }>()
      if (serviceFactories.size) {
        for (const file of [
          'OneNativeError',
          'OneNativePresenter',
          'OneUIKitPresentation',
        ]) {
          const path = join(staged.apple, 'ios/Nitro', file + '.swift')
          const source = readFileSync(path, 'utf8')
          writeFileSync(
            path,
            source.replace(
              /^func (oneNative\w+|oneUIKitDismiss)\(/gm,
              '@usableFromInline\nfunc $1(',
            ),
          )
        }
      }
      writeFileSync(
        join(directory, 'PeachSwiftIncludes.h'),
        `#include ${JSON.stringify(inputs.bridgeHeader)}\n#include ${JSON.stringify(inputs.serviceHeader)}\n`,
      )
      const flags = [
        ...toolchain.compiler.slice(1),
        '-std=c++20',
        toolchain.optimizeSwift ? '-Oz' : '-O2',
        ...(toolchain.debugLines ? ['-gline-tables-only'] : []),
        '-DNDEBUG',
        ...(deferSwiftUI ? ['-DPEACH_DEFER_SWIFTUI=1', '-I' + host] : []),
        '-ffunction-sections',
        '-fdata-sections',
        ...inputs.flags,
        '-include',
        'UIKit/UIKit.h',
        ...webHeaders,
      ]
      const objects: string[] = []
      const deferredFrameworks: Record<string, string[]> = {}
      const serviceLinkInputs: Record<string, string[]> = {}
      const groupLinkInputs: AppleRuntimeGroupInputs[] = []
      const compiledObjects = new Map<string, string>()
      const compiles: Promise<void>[] = []
      let objectCount = 0
      function compile(source: string, destination = objects) {
        const existing = compiledObjects.get(source)
        if (existing) {
          if (!destination.includes(existing)) destination.push(existing)
          return
        }
        const index = objectCount++
        const object = join(directory, 'nitro-' + index + '.o')
        compiledObjects.set(source, object)
        destination.push(object)
        // the key fixes every input, so an object that exists is current
        if (existsSync(object)) return
        const extra = JSON.stringify(
          [source, ...flags].map((value) => portablePath(value, directory)),
        )
        for (const sibling of recent) {
          const last = join(sibling, 'nitro-' + index + '.o')
          const previousSource = relocate(source, directory, sibling)
          if (
            existsSync(last) &&
            existsSync(last + '.d') &&
            existsSync(last + '.inputs') &&
            readFileSync(last + '.d', 'utf8').includes(previousSource)
          ) {
            const current = objectReceipt(sibling, last + '.d', directory, extra)
            const stored = readFileSync(last + '.inputs', 'utf8')
            if (current && current === stored) {
              copyFileSync(last, object, constants.COPYFILE_FICLONE)
              writeFileSync(
                object + '.d',
                readFileSync(last + '.d', 'utf8').replaceAll(
                  sibling + '/',
                  directory + '/',
                ),
              )
              writeFileSync(object + '.inputs', current)
              return
            }
          }
        }
        const plain = source.endsWith('.m')
        compiles.push(
          toolchain
            .run(toolchain.compiler[0], [
              ...(plain
                ? flags.filter((flag) => !flag.startsWith('-std=') && flag !== '-frtti')
                : flags),
              ...(plain ? ['-x', 'objective-c', '-std=gnu11'] : []),
              '-MMD',
              '-MF',
              object + '.d',
              '-c',
              source,
              '-o',
              object,
            ])
            .then(() =>
              writeFileSync(
                object + '.inputs',
                objectReceipt(directory, object + '.d', directory, extra),
              ),
            ),
        )
      }
      for (const source of nitro.sources) compile(source)
      for (const [name, { sources, linkFlags }] of nitro.serviceInputs) {
        const inputs = (serviceLinkInputs[name] = [...linkFlags])
        for (const source of sources) compile(source, inputs)
      }
      const one = join(directory, 'node_modules/one/ios')
      const generated = readdirSync(join(one, 'Generated'))
        .filter((file) => file.endsWith('.swift'))
        .map((file) => join(one, 'Generated', file))
      if (deferAppleSignIn)
        swiftPartitions.set(deferredAppleSignInFramework, [
          deferAppleSignInStyle(
            join(one, 'OneNativeStyle.swift'),
            deferredAppleSignInFramework,
          ),
          deferAppleSignInButton(
            join(one, 'Generated/OneNativeSignInWithAppleButtonView.swift'),
            deferredAppleSignInFramework,
          ),
        ])
      const swiftGroupParts = partitionServices
        ? [
            ...partitionIOSSwiftStyle(join(one, 'OneNativeStyle.swift')),
            ...partitionIOSSwiftSlots(join(one, 'Generated/OneNativeViewSlots.swift')),
            ...['OneNativeAnimationValues.swift', 'OneNativeSwiftUI.swift'].flatMap(
              (file) => partitionIOSSwiftDeclarations(join(one, 'Generated', file)),
            ),
          ]
        : []
      for (const { file } of swiftGroupParts)
        swiftPartitions.set(basename(file, '.swift'), [file])
      const hostControls = swiftUIControls(join(directory, 'node_modules/one'), {
        partitionGroups: partitionServices,
      })
      writeFileSync(join(directory, 'PeachSwiftUIControls.h'), hostControls.header)
      const groupSources: string[] = []
      const groupCompiles: { source: string; inputs: string[] }[] = []
      for (const { condition, symbol, source } of hostControls.linkGroups) {
        const group = groupConditions.get(condition)
        if (!group) throw new Error('Missing One link group for ' + condition)
        const path = join(directory, symbol + '.mm')
        writeFileSync(path, swiftUIControlsPrelude + source)
        groupSources.push(path)
        const inputs: string[] = []
        groupCompiles.push({ source: path, inputs })
        groupLinkInputs.push({
          requires: [group],
          inputs,
          otherwise: ['-Wl,-alias,_PeachSwiftUIEmptyControls,_' + symbol],
        })
      }
      for (const source of hostControls.nativeSources) {
        const condition = partitionServices && swiftGroup(source)
        const group = condition && groupConditions.get(condition)
        if (group) {
          const inputs: string[] = []
          groupCompiles.push({ source, inputs })
          groupLinkInputs.push({ requires: [group], inputs, otherwise: [] })
        } else compile(source)
      }
      compile(join(one, 'OneNativePagerView.mm'))
      const roots = [
        ...controls.map((source) => join(one, source + '.swift')),
        ...[...swiftPartitions.values()].flat(),
        ...(services.includes('OneCrypto') ? [join(one, 'OneCryptoKit.swift')] : []),
        ...(hasWeb
          ? ['OneDOMHostView.swift', 'OneDOMResourceHandler.swift'].map((source) =>
              join(one, 'DOM', source),
            )
          : []),
        ...generated,
        ...hostControlsSources,
        ...(services.includes('OneSDK')
          ? [join(ios, 'PeachNativeHandleTable.swift')]
          : []),
      ]
      const headers = [
        inputs.bridgeHeader,
        ...hostHeaders.map((header) => join(host, header)),
      ]
      // a shared runtime's kit carries the modules app Swift compiles against. their
      // textual interfaces let another compiler than the producer's rebuild them, and
      // library evolution keeps them whole: neither is split across deferred frameworks
      const kitInterface = (name: string) =>
        partitionServices
          ? [
              '-enable-library-evolution',
              '-emit-module-interface-path',
              join(directory, name + '.swiftinterface'),
              // the consumer's rebuild adds the kit's clang flags, which this verifier lacks
              '-no-verify-emitted-module-interface',
            ]
          : []
      const nitroModule = await swiftModule(
        toolchain,
        directory,
        'NitroModules',
        inputs.nitroSwiftSources,
        [
          ...inputs.swiftFlags,
          '-import-underlying-module',
          ...kitInterface('NitroModules'),
        ],
        headers,
        '-O',
        recent,
        directory,
      )
      // the API app Swift packages compile against, its own module as on macOS;
      // nest under the module name so clang loads it on demand and never collides with swift-controls-state
      const packageSearchRoot = join(directory, swiftPackagesBridge)
      const packageBridge = join(packageSearchRoot, 'OneSwiftPackagesBridge')
      mkdirSync(packageBridge, { recursive: true })
      copyFileSync(
        join(one, 'OneNativeSourceEventsBridge.h'),
        join(packageBridge, 'OneNativeSourceEventsBridge.h'),
      )
      writeFileSync(
        join(packageBridge, 'module.modulemap'),
        'module OneSwiftPackagesBridge {\n  header "OneNativeSourceEventsBridge.h"\n  export *\n}\n',
      )
      const packageSearch = ['-I', packageSearchRoot]
      const packagesModule = await swiftModule(
        toolchain,
        directory,
        'OneSwiftPackages',
        swiftPackageSources.map((source) => join(one, source)),
        [
          ...packageSearch,
          '-Xfrontend',
          '-import-module',
          '-Xfrontend',
          'OneSwiftPackagesBridge',
          ...kitInterface('OneSwiftPackages'),
        ],
        [join(packageBridge, 'OneNativeSourceEventsBridge.h')],
        '-O',
        recent,
        directory,
      )
      const serviceSwiftFlags = [
        ...inputs.swiftFlags.filter(
          (flag, index) =>
            !deferPhotoServices ||
            (flag !== 'ONE_GROUP_PHOTOS' &&
              inputs.swiftFlags[index + 1] !== 'ONE_GROUP_PHOTOS'),
        ),
        ...packageSearch,
      ]
      const controlFlags = [
        ...serviceSwiftFlags,
        '-Xfrontend',
        '-import-module',
        '-Xfrontend',
        'OneSwiftPackages',
        ...groups.flatMap((group) => ['-D', group]),
        '-Xcc',
        '-I' + one,
        '-import-objc-header',
        join(host, 'PeachSwiftBridge.h'),
      ]
      const hostDependencies = oneSwiftHostDependencies(
        one,
        [...roots, join(directory, 'PeachSwiftUIControls.h'), ...groupSources],
        { OneUpdatesLauncher: updatesLauncher },
      )
      const controlsModule = await swiftControls(
        toolchain,
        swiftVersion.stdout,
        slots,
        directory,
        [
          ...roots,
          // the generated control glue names One's hand-written views too
          ...hostDependencies,
          ...swiftSources,
          ...[...staticServices.values()].map(({ swift }) => swift),
        ],
        controlFlags,
        swiftPartitions,
        partitionServices
          ? new Set([
              ...swiftSources,
              ...[...staticServices.values()].map(({ swift }) => swift),
              ...[...roots, ...hostDependencies].filter(swiftGroup),
            ])
          : undefined,
        deferSwiftUI,
      )
      const swift = [nitroModule, packagesModule, controlsModule.object]
      if (controlsModule.serviceArchive) swift.push(controlsModule.serviceArchive)
      writeFileSync(
        join(directory, 'One-Swift.h'),
        '#ifdef __cplusplus\n#include ' +
          JSON.stringify(inputs.umbrellaHeader) +
          '\n#else\n#include "PeachOneControls-Swift.h"\n#endif\n',
      )
      for (const { source, inputs } of groupCompiles) compile(source, inputs)
      if (partitionServices) {
        for (const { group, frameworks } of selection) {
          if (
            (deferAppleSignIn && group === 'account') ||
            (deferPhotoServices && group === 'photos')
          )
            continue
          groupLinkInputs.push({
            requires: [group],
            inputs: frameworks.flatMap((name) => ['-framework', name]),
            otherwise: [],
          })
        }
      }
      // the generated bridges include the Swift modules' headers
      compile(join(one, '../cpp/OneNativeSyncHost.cpp'))
      compile(join(one, 'OneNativeSyncBridge.mm'))
      if (includeReactNative) compile(join(one, 'OneNativeAsyncActionModule.m'))
      const optionalNative = new Set<string>()
      for (const [name, { native }] of staticServices) {
        const files = (serviceLinkInputs[name] = [])
        compile(native, files)
        for (const source of inputs.serviceSources.get(name)!.native) {
          if (source === join(one, 'Nitro/OneLaunchScreen.m')) continue
          compile(source, files)
          optionalNative.add(source)
        }
      }
      for (const { service } of runtimeDeferredServices.values()) {
        for (const source of inputs.serviceSources.get(service)!.native)
          optionalNative.add(source)
      }
      for (const source of inputs.sources) {
        if (source === join(one, 'Nitro/OneLaunchScreen.m')) continue
        if (partitionServices && source === registration) continue
        if (optionalNative.has(source)) continue
        compile(source === registration ? registry : source)
      }
      const groupedSwiftObjects = new Set<string>()
      for (const { file, condition, otherwise } of swiftGroupParts) {
        const partition = basename(file, '.swift')
        const object = controlsModule.deferredObjects[partition]
        if (!object) throw new Error('Missing One Swift group object: ' + partition)
        const groups = condition.split(' && ').map((condition) => {
          const group = groupConditions.get(condition)
          if (!group) throw new Error('Missing One link group for ' + condition)
          return group
        })
        groupLinkInputs.push({ requires: groups, inputs: [object], otherwise })
        groupedSwiftObjects.add(partition)
      }
      for (const [framework, object] of Object.entries(controlsModule.deferredObjects))
        if (!groupedSwiftObjects.has(framework)) deferredFrameworks[framework] = [object]
      for (const [framework, factory] of serviceFactories)
        compile(factory, deferredFrameworks[framework])
      if (partitionServices) {
        const appleButton = deferredFrameworks[deferredAppleSignInFramework]
        if (appleButton?.length)
          groupLinkInputs.push({
            requires: ['account'],
            framework: deferredAppleSignInFramework,
            inputs: appleButton,
            otherwise: [],
          })
        for (const [
          partition,
          { service, framework, registry },
        ] of runtimeDeferredServices) {
          const frameworkInputs = deferredFrameworks[partition]!
          for (const source of inputs.serviceSources.get(service)!.native)
            if (source !== join(one, 'Nitro/OneLaunchScreen.m'))
              compile(source, frameworkInputs)
          const photo = framework === deferredPhotoServicesFramework
          const requires = photo ? [service, 'deferredPhotos'] : [service]
          groupLinkInputs.push({
            requires,
            framework,
            inputs: frameworkInputs,
            otherwise: [],
          })
          const registryInputs: string[] = []
          compile(registry, registryInputs)
          groupLinkInputs.push({ requires, inputs: registryInputs, otherwise: [] })
          if (photo) {
            const staticInputs = [...frameworkInputs]
            compile(staticDeferredServiceRegistry(directory, service), staticInputs)
            groupLinkInputs.push({
              requires: [service],
              excludes: ['deferredPhotos'],
              inputs: staticInputs,
              otherwise: [],
            })
          }
          delete deferredFrameworks[partition]
        }
        delete deferredFrameworks[deferredAppleSignInFramework]
      }
      await Promise.all(compiles)
      for (const object of compiledObjects.values()) {
        const dependencies = object + '.d'
        if (
          existsSync(dependencies) &&
          readFileSync(dependencies, 'utf8').includes(repo + '/')
        )
          throw new Error('one-services compiled against the checkout: ' + dependencies)
      }
      return {
        objects: [...swift, ...objects],
        deferredAppleSignInObjects:
          deferredFrameworks[deferredAppleSignInFramework] ?? [],
        deferredAccountServiceObjects:
          deferredFrameworks[deferredAccountServicesFramework] ?? [],
        deferredPhotoServiceObjects:
          deferredFrameworks[deferredPhotoServicesFramework] ?? [],
        deferredAudioObjects: deferredFrameworks[deferredAudioFramework] ?? [],
        deferredSpeechObjects: deferredFrameworks[deferredSpeechFramework] ?? [],
        deferredSwiftUIObjects: controlsModule.swiftUI ? [controlsModule.swiftUI] : [],
        flags: [
          ...inputs.flags,
          ...groups.map((group) => '-D' + group),
          ...(deferSwiftUI ? ['-DPEACH_DEFER_SWIFTUI=1'] : []),
          ...webHeaders,
        ],
        swiftFlags: serviceSwiftFlags,
        nativeFlags: nitro.flags,
        linkFlags: [
          ...nitro.linkFlags,
          ...(partitionServices
            ? []
            : frameworks.flatMap((name) => ['-framework', name])),
        ],
        headers,
        serviceLinkInputs: [JSON.stringify(serviceLinkInputs)],
        groupLinkInputs: [JSON.stringify(groupLinkInputs)],
      }
    },
  )
  const groupLinkInputs: unknown = JSON.parse(module.groupLinkInputs[0] ?? '[]')
  const serviceLinkInputs: unknown = JSON.parse(module.serviceLinkInputs[0] ?? '{}')
  if (!isAppleRuntimeGroupInputs(groupLinkInputs))
    throw new Error('Invalid One group link inputs')
  if (
    !jsonRecord(serviceLinkInputs, (inputs): inputs is string[] =>
      jsonArray(inputs, jsonString),
    )
  )
    throw new Error('Invalid One service link inputs')
  return {
    ...module,
    groupLinkInputs,
    serviceLinkInputs,
    deferredFrameworks: {
      [deferredAppleSignInFramework]: module.deferredAppleSignInObjects,
      [deferredAccountServicesFramework]: module.deferredAccountServiceObjects,
      [deferredPhotoServicesFramework]: module.deferredPhotoServiceObjects,
      [deferredAudioFramework]: module.deferredAudioObjects,
      [deferredSpeechFramework]: module.deferredSpeechObjects,
    },
  }
}
