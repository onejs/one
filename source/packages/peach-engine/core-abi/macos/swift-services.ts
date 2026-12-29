import { writeFileSync } from 'node:fs'
import { dirname, join, relative } from 'node:path'
import { fileURLToPath } from 'node:url'
import { oneNativeSources } from '../../../one-native-engine/src/serviceGraph'
import { oneSdkInputs } from '../build/one-sdk'
import { swiftModule } from '../build/swift-module'
import { nitroBuildInputs, nitroSwiftInputs } from '../native/nitro-build'
import type { OneSwiftImplementation } from '../../../one-native-engine/src/nitroInputs'
import type { SdkLinkSelection } from '../../../one-v3/native/apple/sdk-generator/app'

const here = dirname(fileURLToPath(import.meta.url))
const abi = dirname(here)

const macServiceClasses = new Map([
  ['OneAdaptive', 'HybridOneAdaptive'],
  ['OneBrowser', 'HybridMacOneBrowser'],
  ['OneDevice', 'HybridOneDevice'],
  ['OneHaptics', 'HybridOneHaptics'],
  ['OneMotion', 'HybridMacOneMotion'],
  ['OnePurchases', 'HybridMacOnePurchases'],
  ['OneScreenCapture', 'HybridOneScreenCapture'],
  ['OneSecureStore', 'HybridMacOneSecureStore'],
  ['OneSpeech', 'HybridMacOneSpeech'],
  ['OneSpeechSynthesis', 'HybridMacOneSpeechSynthesis'],
])

export const macSwiftServiceNames = new Set([
  ...macServiceClasses.keys(),
  'OneAudio',
  'OneFetch',
  'OneFileSystem',
  'OneImagePicker',
  'OneNativeModules',
  'OneNotifications',
  'OneProtectedStore',
  'OneSDK',
  'OneUpdates',
])

export const macNitroRuntimeSources = [
  join(here, 'PeachMacAdaptive.mm'),
  join(abi, 'native/jsi/JscRuntime.cpp'),
  join(abi, 'native/PeachNitro.cpp'),
  join(abi, 'native/PeachModuleRegistry.cpp'),
  join(abi, 'native/PeachDispatcher.mm'),
]

export function macOneServiceFrameworks(services: readonly string[]) {
  const frameworks = new Set<string>()
  if (services.includes('OneAudio')) {
    frameworks.add('AVFoundation')
    frameworks.add('MediaPlayer')
    frameworks.add('MediaToolbox')
    frameworks.add('UniformTypeIdentifiers')
  }
  if (services.includes('OneFileSystem')) {
    frameworks.add('UniformTypeIdentifiers')
  }
  if (services.includes('OneNativeModules')) {
    frameworks.add('SwiftUI')
  }
  if (services.includes('OneNotifications')) {
    frameworks.add('UserNotifications')
  }
  if (services.includes('OneProtectedStore') || services.includes('OneSecureStore')) {
    frameworks.add('LocalAuthentication')
    frameworks.add('Security')
  }
  if (services.includes('OneSpeech')) {
    frameworks.add('AVFoundation')
    frameworks.add('Speech')
  }
  if (services.includes('OneSpeechSynthesis')) {
    frameworks.add('AVFoundation')
  }
  return [...frameworks]
}

export async function buildMacSwiftServices(
  repo: string,
  output: string,
  services: string[],
  sdkPath: string,
  deploymentTarget: string,
  run: (command: string, args: string[]) => Promise<void>,
  sdkFrameworks: string[],
  sdkSelection: SdkLinkSelection | undefined,
  separateSdkBindings: boolean,
  simulators: boolean,
) {
  const platformImplementations = new Map<string, OneSwiftImplementation>()
  for (const name of services) {
    const className = macServiceClasses.get(name)
    if (className) {
      platformImplementations.set(name, {
        className,
        source: join(here, 'services', name + '.swift'),
      })
    }
  }
  const inputs = nitroSwiftInputs(
    repo,
    output,
    services,
    'macosx',
    oneNativeSources,
    services.includes('OneUpdates') ? join(abi, 'ios/OneV3Updates.swift') : '',
    false,
    platformImplementations,
  )
  if (Object.keys(inputs.unavailable).length) {
    throw new Error(JSON.stringify(inputs.unavailable))
  }
  const toolchain = {
    sdk: 'macosx',
    sdkPath,
    target: 'arm64-apple-macos' + deploymentTarget,
    optimizeSwift: true,
    debugLines: false,
    run,
  }
  const bridge = join(output, 'OneMacServiceBridge.h')
  const adaptiveHeader = join(here, 'PeachMacAdaptive.h')
  const peachMac = join(here, '../peach/macos')
  const appHomeHeader = join(oneNativeSources.apple, 'macos/OneMacAppHome.h')
  writeFileSync(
    bridge,
    [
      relative(output, inputs.bridgeHeader),
      relative(output, inputs.serviceHeader),
      'PeachMacAdaptive.h',
      'PeachMacPresenter.h',
      'macos/OneMacAppHome.h',
      ...(simulators ? ['workspace/PeachSimulators.h'] : []),
    ]
      .map((path) => '#include "' + path + '"\n')
      .join(''),
  )
  const headers = [
    bridge,
    inputs.bridgeHeader,
    inputs.serviceHeader,
    adaptiveHeader,
    join(here, 'PeachMacPresenter.h'),
    appHomeHeader,
  ]
  const nitro = await swiftModule(
    toolchain,
    output,
    'NitroModules',
    inputs.nitroSwiftSources,
    [...inputs.swiftFlags, '-import-underlying-module'],
    headers,
  )
  const bridgeIncludeFlags = [
    '-Xcc',
    '-I' + here,
    '-Xcc',
    '-I' + oneNativeSources.apple,
    ...(simulators ? ['-Xcc', '-I' + peachMac] : []),
  ]
  const controls = await swiftModule(
    toolchain,
    output,
    'PeachOneControls',
    [
      ...inputs.swiftSources,
      ...(services.includes('OneSDK') ? [join(here, 'PeachMacSDKView.swift')] : []),
      ...(simulators ? [join(peachMac, 'workspace/PeachSimulatorsTable.swift')] : []),
    ],
    [...inputs.swiftFlags, ...bridgeIncludeFlags, '-import-objc-header', bridge],
    headers,
  )
  writeFileSync(join(output, 'One-Swift.h'), '#include "' + inputs.umbrellaHeader + '"\n')
  const sdk = separateSdkBindings
    ? null
    : await oneSdkInputs(sdkFrameworks, sdkSelection, 'macos')
  const bindings = sdk
    ? [
        await swiftModule(
          toolchain,
          output,
          'OneMacSDKBindings',
          [...sdk.files.values()],
          [
            ...inputs.swiftFlags,
            ...bridgeIncludeFlags,
            '-I',
            output,
            '-module-alias',
            'One=PeachOneControls',
            ...sdk.support(join(output, 'sdk-support'), sdkPath),
            ...sdk.swiftFlags,
          ],
          headers,
          '-Osize',
        ),
      ]
    : []
  return {
    objects: [nitro, controls, ...bindings],
    sources: inputs.sources,
    flags: inputs.flags,
  }
}

export async function buildMacOneServices({
  repo,
  output,
  services,
  sdkPath,
  deploymentTarget,
  run,
  excludeSwiftServices = [],
  sdkFrameworks = [],
  sdkSelection,
  separateSdkBindings = false,
  simulators = false,
}: {
  repo: string
  output: string
  services: readonly string[]
  sdkPath: string
  deploymentTarget: string
  run: (command: string, args: string[]) => Promise<void>
  excludeSwiftServices?: readonly string[]
  sdkFrameworks?: string[]
  sdkSelection?: SdkLinkSelection
  /** a runtime slice ships the bindings as parts an installed build selects from */
  separateSdkBindings?: boolean
  /** the app imports packages/one-runtime/src/macos/simulators.ts, whose views reach it as AppKit handles */
  simulators?: boolean
}) {
  const selected = [...new Set(services)].filter(
    (name) => name !== 'OneSDK' || sdkFrameworks.length > 0 || simulators,
  )
  const nitro = nitroBuildInputs(repo, output, 'macos', selected)
  const objects: string[] = []
  if (selected.includes('OneCrypto')) {
    objects.push(
      await swiftModule(
        {
          sdk: 'macosx',
          sdkPath,
          target: 'arm64-apple-macos' + deploymentTarget,
          optimizeSwift: true,
          debugLines: false,
          run,
        },
        output,
        'OneCryptoKit',
        [join(oneNativeSources.apple, 'ios/OneCryptoKit.swift')],
        [],
        [],
      ),
    )
  }
  const excluded = new Set(excludeSwiftServices)
  const swiftServices = selected.filter(
    (name) => macSwiftServiceNames.has(name) && !excluded.has(name),
  )
  const swift = swiftServices.length
    ? await buildMacSwiftServices(
        repo,
        output,
        swiftServices,
        sdkPath,
        deploymentTarget,
        run,
        sdkFrameworks,
        sdkSelection,
        separateSdkBindings,
        simulators,
      )
    : undefined
  if (swift) objects.push(...swift.objects)
  return {
    objects,
    runtimeSources: macNitroRuntimeSources,
    nitroSources: nitro.sources,
    swiftSources: swift?.sources ?? [],
    nitroFlags: nitro.flags,
    swiftFlags: swift?.flags ?? [],
    linkFlags: nitro.linkFlags,
    frameworks: macOneServiceFrameworks(selected),
  }
}
