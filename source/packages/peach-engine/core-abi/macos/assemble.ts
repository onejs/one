import { execFileSync } from 'node:child_process'
import { cpSync, existsSync, mkdirSync, readdirSync, rmSync } from 'node:fs'
import { basename, dirname, join, resolve } from 'node:path'
import { frameworkFile } from '@one/bundler/framework-files'
import { nativeAppInput } from '@one/native-engine/app-input'
import { writeNativeAssets } from '../../../one-native-engine/src/nativeAssets'
import {
  compileIOSAppImageTool,
  writePlist,
} from '../../../one-v3/src/build/ios/iosAppShell'
import { appleToolchainInfo } from '../../../one-v3/src/build/ios/iosArchive'
import { linkAppleProgram } from '../apple/link'
import {
  prepareBunProgram,
  prepareBunProgramAsync,
  type PrepareBunProgramOptions,
} from '../closure/bun-program'
import { codesign, type MacRelease } from './distribute'
import type { bundleCoreApp } from '@one/native-engine/bundle-app'
import type { NativeAppManifest } from 'one/native'

export const minimumMacOS = '27.0'

type PrepareMacOSLinkOptions = {
  output: string
  aot?: Awaited<ReturnType<typeof bundleCoreApp>>['aot']
  bunCompiler: string
  engineObject: string
  sdkPath: string
  // a development app's program is its host globals, so the built-ins they and the dev
  // server's code replace stay writable, as on iOS
  developmentEntry?: string
  keepNames?: boolean
}

function macOSBunProgramOptions({
  output,
  aot,
  bunCompiler,
  engineObject,
  sdkPath,
  developmentEntry,
  keepNames = false,
}: PrepareMacOSLinkOptions): PrepareBunProgramOptions {
  const development = developmentEntry !== undefined
  const entry = developmentEntry ?? aot?.entry
  if (!entry) throw new Error('macOS app needs an AoT graph')
  // a development worker takes its body from the dev server, as on iOS
  const developmentWorker = join(output, 'one-background-dev-worker.ts')
  if (development)
    cpSync(
      nativeAppInput(join(import.meta.dirname, '../ios/one-background-dev-worker.ts')),
      developmentWorker,
    )
  return {
    engineObject,
    compiler: bunCompiler,
    sdk: 'macosx',
    sdkPath,
    aot: true,
    keepNames,
    entry,
    workerEntries: development ? [developmentWorker] : aot?.workerEntries,
    work: join(output, 'bun'),
    define: aot?.graph.define ?? {},
    tsconfig: development ? undefined : join(output, 'aot/tsconfig.json'),
    cacheSources:
      aot && !development ? join(output, 'aot/node_modules/one-native-aot') : undefined,
  }
}

function macOSLinker(sdkPath: string, program: ReturnType<typeof prepareBunProgram>) {
  return (binary: string, inputs: string[], deploymentTarget = minimumMacOS) => {
    linkAppleProgram({
      sdk: 'macosx',
      sdkPath,
      deploymentTarget,
      program: program.program,
      binary,
      inputs,
    })
    program.stamp(binary)
  }
}

export function prepareMacOSLink(options: PrepareMacOSLinkOptions) {
  const bunOptions = macOSBunProgramOptions(options)
  const started = performance.now()
  try {
    return macOSLinker(options.sdkPath, prepareBunProgram(bunOptions))
  } finally {
    console.error(
      `[mac-build] Bun AOT ${((performance.now() - started) / 1000).toFixed(2)}s`,
    )
  }
}

export async function prepareMacOSLinkAsync(options: PrepareMacOSLinkOptions) {
  const bunOptions = macOSBunProgramOptions(options)
  const started = performance.now()
  try {
    return macOSLinker(options.sdkPath, await prepareBunProgramAsync(bunOptions))
  } finally {
    console.error(
      `[mac-build] Bun AOT ${((performance.now() - started) / 1000).toFixed(2)}s`,
    )
  }
}

export function assembleMacOSApp({
  output,
  deploymentTarget = minimumMacOS,
  appName,
  displayName = appName,
  executableName = 'One',
  bundleId,
  notifications,
  calendar,
  audio,
  faceUsage,
  trackingUsage,
  cameraUsage,
  speech,
  urlSchemes,
  icon,
  imageTool,
  projectRoot,
  nativeRoutePackage,
  category,
  signingIdentity,
  entitlements,
  provisioningProfile,
  extraResources,
  nativeAssets,
  devURL,
  link,
  hostScript,
  inputs,
  dylibs,
  release,
  developmentEntry,
}: {
  output: string
  deploymentTarget?: string
  appName: string
  displayName?: string
  executableName?: string
  bundleId: string
  notifications?: NativeAppManifest['notifications']
  calendar?: NativeAppManifest['calendar']
  audio?: NativeAppManifest['audio']
  faceUsage?: string
  trackingUsage?: NonNullable<NonNullable<NativeAppManifest['ios']>['infoPlist']>[string]
  cameraUsage?: string
  speech?: NativeAppManifest['speech']
  urlSchemes?: readonly string[]
  icon?: NativeAppManifest['icon']
  imageTool?: string
  projectRoot: string
  nativeRoutePackage?: string
  category?: string
  signingIdentity: string
  entitlements: string
  provisioningProfile?: string
  extraResources?: string
  nativeAssets?: Awaited<ReturnType<typeof bundleCoreApp>>['nativeAssets']
  devURL: URL | null
  link: ReturnType<typeof prepareMacOSLink>
  hostScript: string
  inputs: string[]
  dylibs: string[]
  release?: MacRelease
  developmentEntry?: string
}) {
  if (!appName.trim() || /[/:\u0000-\u001f]/.test(appName))
    throw new Error('invalid app name')
  if (!displayName.trim() || /[/:\u0000-\u001f]/.test(displayName))
    throw new Error('invalid display name')
  if (!executableName.trim() || /[/:\u0000-\u001f]/.test(executableName))
    throw new Error('invalid executable name')
  if (!/^[A-Za-z0-9.-]+$/.test(bundleId)) throw new Error('invalid bundle identifier')
  for (const scheme of urlSchemes ?? [])
    if (!/^[A-Za-z][A-Za-z0-9+.-]*$/.test(scheme))
      throw new Error(`invalid URL scheme ${scheme}`)
  if (provisioningProfile && signingIdentity === '-')
    throw new Error('a provisioning profile requires a signing identity')
  const bundle = join(output, appName + '.app')
  rmSync(bundle, { recursive: true, force: true })
  const resources = join(bundle, 'Contents/Resources')
  const binary = join(bundle, 'Contents/MacOS', executableName)
  const signingFlags = ['-f', '-s', signingIdentity]
  if (signingIdentity !== '-') signingFlags.push('--options', 'runtime', '--timestamp')
  const profile = join(bundle, 'Contents/embedded.provisionprofile')
  mkdirSync(resources, { recursive: true })
  mkdirSync(dirname(binary), { recursive: true })
  if (extraResources) cpSync(resolve(extraResources), resources, { recursive: true })
  if (nativeAssets !== undefined) writeNativeAssets(resources, nativeAssets)
  writeMacIcon(
    output,
    icon
      ? resolve(projectRoot, icon.source)
      : frameworkFile('packages/one-v3/src/build/one-icon.png'),
    icon?.backgroundColor ?? '#ffffff',
    resources,
    imageTool,
  )
  const bundledHost = join(resources, 'host.js')
  if (devURL && !developmentEntry) cpSync(hostScript, bundledHost)
  else rmSync(bundledHost, { force: true })
  rmSync(join(resources, 'app.js'), { force: true })
  writePlist(join(bundle, 'Contents/Info.plist'), {
    CFBundleExecutable: executableName,
    CFBundleIdentifier: bundleId,
    CFBundleName: displayName,
    CFBundleDisplayName: displayName,
    CFBundlePackageType: 'APPL',
    NSHighResolutionCapable: true,
    LSMinimumSystemVersion: deploymentTarget,
    ...(nativeRoutePackage && { PeachNativeRoutePackage: nativeRoutePackage }),
    CFBundleIconFile: 'AppIcon',
    ...(category && { LSApplicationCategoryType: category }),
    ...(notifications && { OneNativeNotificationsEnabled: true }),
    ...(notifications?.push && { OneNativeNotificationsPush: true }),
    ...(calendar?.usage && { NSCalendarsFullAccessUsageDescription: calendar.usage }),
    ...(calendar?.remindersUsage && {
      NSRemindersFullAccessUsageDescription: calendar.remindersUsage,
    }),
    ...(cameraUsage !== undefined && { NSCameraUsageDescription: cameraUsage }),
    ...((audio?.microphone ?? speech?.microphone) && {
      NSMicrophoneUsageDescription: audio?.microphone ?? speech?.microphone,
    }),
    ...(speech && { NSSpeechRecognitionUsageDescription: speech.recognition }),
    ...(faceUsage && { NSFaceIDUsageDescription: faceUsage }),
    ...(typeof trackingUsage === 'string' && {
      NSUserTrackingUsageDescription: trackingUsage,
    }),
    ...(urlSchemes?.length && {
      CFBundleURLTypes: [
        { CFBundleURLName: bundleId, CFBundleURLSchemes: [...urlSchemes] },
      ],
    }),
    ...(devURL && {
      PeachBundleURL: devURL.href,
      NSAppTransportSecurity: { NSAllowsLocalNetworking: true },
    }),
    ...(release && {
      CFBundleShortVersionString: release.version,
      CFBundleVersion: release.buildNumber,
    }),
    ...(release?.sparkle && {
      SUFeedURL: release.sparkle.feed.href,
      ...(release.sparkle.publicKey && { SUPublicEDKey: release.sparkle.publicKey }),
      ...(release.desktopChannel
        ? {
            PeachUpdateChannel: release.desktopChannel,
            SUEnableAutomaticChecks: true,
            SUAutomaticallyUpdate: true,
            SUAllowsAutomaticUpdates: true,
            NSAppTransportSecurity: { NSAllowsLocalNetworking: true },
            ...(release.desktopChannel === 'production' && {
              CFBundleURLTypes: [
                {
                  CFBundleURLName: bundleId,
                  CFBundleURLSchemes: ['peach'],
                  CFBundleTypeRole: 'Viewer',
                },
              ],
            }),
          }
        : {
            SUVerifyUpdateBeforeExtraction: true,
            SURequireSignedFeed: true,
          }),
    }),
    ...(release &&
      !release.sparkle && {
        CFBundleInfoDictionaryVersion: '6.0',
        CFBundleSupportedPlatforms: ['MacOSX'],
        ...appleToolchainInfo('macosx'),
      }),
  })
  const swiftFrameworks = join(bundle, 'Contents/Frameworks')
  mkdirSync(swiftFrameworks, { recursive: true })
  rmSync(join(swiftFrameworks, 'ReactNativeDependencies.framework'), {
    recursive: true,
    force: true,
  })
  const libraryNames = new Set(dylibs.map((library) => basename(library)))
  for (const name of readdirSync(swiftFrameworks)) {
    if (
      /^(OneSwiftPackage_|OneSwiftPMDeps|libOne)\w*\.dylib$/.test(name) &&
      !libraryNames.has(name)
    )
      rmSync(join(swiftFrameworks, name))
  }
  if (dylibs.length) {
    for (const library of dylibs) {
      const installed = join(swiftFrameworks, basename(library))
      if (library.endsWith('.framework')) {
        rmSync(installed, { recursive: true, force: true })
        cpSync(library, installed, { recursive: true, verbatimSymlinks: true })
      } else {
        cpSync(library, installed)
      }
      codesign([...signingFlags, installed])
    }
  }
  const embeddedSparkle = join(swiftFrameworks, 'Sparkle.framework')
  rmSync(embeddedSparkle, { recursive: true, force: true })
  if (release?.sparkle) {
    mkdirSync(swiftFrameworks, { recursive: true })
    // runner-toolchain-platform: darwin
    execFileSync(
      'ditto',
      [join(release.sparkle.dir, 'Sparkle.framework'), embeddedSparkle],
      {
        stdio: 'inherit',
      },
    )
    const version = join(embeddedSparkle, 'Versions/Current')
    for (const component of [
      'Autoupdate',
      'Updater.app',
      'XPCServices/Installer.xpc',
      'XPCServices/Downloader.xpc',
    ])
      codesign([...signingFlags, join(version, component)])
    codesign([...signingFlags, version])
    inputs = [
      ...inputs,
      '-F' + swiftFrameworks,
      '-framework',
      'Sparkle',
      ...(!dylibs.length ? ['-Wl,-rpath,@executable_path/../Frameworks'] : []),
    ]
  }
  const linkStarted = performance.now()
  link(binary, inputs, deploymentTarget)
  console.error(
    `[mac-build] link and stamp ${((performance.now() - linkStarted) / 1000).toFixed(2)}s`,
  )
  const extractedDsym = !devURL || !release
  if (extractedDsym) {
    // runner-toolchain-platform: darwin
    execFileSync(
      'xcrun',
      ['dsymutil', binary, '-o', join(output, basename(bundle) + '.dSYM')],
      {
        stdio: 'inherit',
      },
    )
  }
  if (release || extractedDsym)
    // runner-toolchain-platform: darwin
    execFileSync('xcrun', ['strip', '-S', '-x', binary], { stdio: 'inherit' })
  if (provisioningProfile) cpSync(resolve(provisioningProfile), profile)
  else rmSync(profile, { force: true })
  const signStarted = performance.now()
  codesign([...signingFlags, '--entitlements', entitlements, bundle])
  console.error(
    `[mac-build] sign ${((performance.now() - signStarted) / 1000).toFixed(2)}s`,
  )
  return bundle
}

// a squircle on the macOS icon grid at every size an .icns carries
export function writeMacIcon(
  output: string,
  source: string,
  background: string,
  resources: string,
  imageTool?: string,
) {
  const tool = imageTool ?? join(output, 'prepare-image')
  if (!imageTool && !existsSync(tool)) compileIOSAppImageTool(tool)
  const iconset = join(output, 'AppIcon.iconset')
  rmSync(iconset, { recursive: true, force: true })
  mkdirSync(iconset)
  for (const points of [16, 32, 128, 256, 512])
    for (const scale of [1, 2])
      execFileSync(tool, [
        source,
        join(iconset, `icon_${points}x${points}${scale === 2 ? '@2x' : ''}`),
        'mac',
        background,
        String(points * scale),
      ])
  // runner-toolchain-platform: darwin
  execFileSync('iconutil', ['-c', 'icns', iconset, '-o', join(resources, 'AppIcon.icns')])
}
