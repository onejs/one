import { execFileSync } from 'node:child_process'
import { cpSync, existsSync, mkdirSync, mkdtempSync, readdirSync, rmSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { loadOneOptions } from '@one/bundler/project-options'
import { writePlist } from './iosAppShell'
import { iosBundleImages, missingIOSPurposeStrings } from './iosPurposeStrings'

function run(command: string, args: string[]) {
  return execFileSync(command, args, { encoding: 'utf8', windowsHide: true }).trim()
}

function readInfo(plist: string, key: string) {
  return run('plutil', ['-extract', key, 'raw', '-o', '-', plist])
}

function readPlist(path: string): Record<string, unknown> {
  return JSON.parse(run('plutil', ['-convert', 'json', '-o', '-', path]))
}

const embeddedKeys = [
  'CFBundleIdentifier',
  'CFBundleExecutable',
  'CFBundlePackageType',
  'CFBundleShortVersionString',
  'CFBundleVersion',
  'MinimumOSVersion',
]

// the toolchain fields Xcode stamps into an app's Info.plist, which App Store
// Connect reads to accept the SDK and Xcode an upload was built with
export function appleToolchainInfo(sdk: 'iphoneos' | 'macosx') {
  // runner-toolchain-platform: darwin
  const [xcode, xcodeBuild] = run('xcodebuild', ['-version']).split('\n')
  const xcodeVersion = /^Xcode (\d+)(?:\.(\d+))?/.exec(xcode ?? '')
  if (!xcodeVersion || !xcodeBuild?.startsWith('Build version '))
    throw new Error('could not read Xcode build metadata')
  const [, major, minor = '0'] = xcodeVersion
  // runner-toolchain-platform: darwin
  const sdkVersion = run('xcrun', ['--sdk', sdk, '--show-sdk-version'])
  // runner-toolchain-platform: darwin
  const sdkBuild = run('xcrun', ['--sdk', sdk, '--show-sdk-build-version'])
  return {
    DTPlatformName: sdk,
    DTPlatformVersion: sdkVersion,
    DTPlatformBuild: sdkBuild,
    DTSDKName: sdk + sdkVersion,
    DTSDKBuild: sdkBuild,
    DTXcode: major!.padStart(2, '0') + minor.padEnd(2, '0'),
    DTXcodeBuild: xcodeBuild.slice('Build version '.length),
    DTCompiler: 'com.apple.compilers.llvm.clang.1_0',
    // runner-toolchain-platform: darwin
    BuildMachineOSBuild: run('sw_vers', ['-buildVersion']),
  }
}

// App Store Connect refuses these only after the upload succeeds, so the
// archive and the signer refuse them first
export function assertIOSStoreReady(app: string) {
  const problems: string[] = []
  const info = readPlist(join(app, 'Info.plist'))
  const executable = String(info.CFBundleExecutable ?? '')
  const icons = info.CFBundleIcons
  const icon =
    icons && typeof icons === 'object' && 'CFBundlePrimaryIcon' in icons
      ? icons.CFBundlePrimaryIcon
      : undefined
  // the One ball fills in for a missing app.icon under its own icon name
  if (
    !icon ||
    typeof icon !== 'object' ||
    !('CFBundleIconName' in icon) ||
    icon.CFBundleIconName !== 'AppIcon'
  )
    problems.push('the app has no icon: set app.icon')
  const purposes = (bundle: string, plist: Record<string, unknown>, images: string[]) => {
    for (const [key, frameworks] of missingIOSPurposeStrings(plist, images))
      problems.push(`${bundle} links ${frameworks.join(', ')} without ${key}`)
  }
  purposes('the app', info, iosBundleImages(app, join(app, executable)))
  for (const directory of ['Frameworks', 'PlugIns']) {
    const parent = join(app, directory)
    if (!existsSync(parent)) continue
    for (const entry of readdirSync(parent)) {
      if (!entry.endsWith('.framework') && !entry.endsWith('.appex')) continue
      const bundle = `${directory}/${entry}`
      const plistPath = join(parent, entry, 'Info.plist')
      if (!existsSync(plistPath)) {
        problems.push(`${bundle} has no Info.plist`)
        continue
      }
      const plist = readPlist(plistPath)
      const missing = embeddedKeys.filter(
        (key) => typeof plist[key] !== 'string' || !plist[key],
      )
      if (missing.length) problems.push(`${bundle} has no ${missing.join(', ')}`)
      const image = join(parent, entry, String(plist.CFBundleExecutable ?? ''))
      if (!plist.CFBundleExecutable || !existsSync(image))
        problems.push(`${bundle} has no executable`)
      else if (entry.endsWith('.appex')) purposes(bundle, plist, [image])
    }
  }
  if (problems.length)
    throw new Error(`the App Store would reject this app: ${problems.join('; ')}`)
}

function signBundle(bundle: string) {
  run('codesign', [
    '--force',
    '--sign',
    '-',
    '--preserve-metadata=identifier,entitlements,flags',
    bundle,
  ])
}

export async function archiveIOSApp(
  root: string,
  source: string,
  output: string,
  build: string,
  requestedTeam?: string,
) {
  const { native } = await loadOneOptions(resolve(root))
  const manifest = native && native.app
  const ios = manifest && manifest.ios
  const team = requestedTeam ?? (ios && ios.teamId)
  if (
    !manifest ||
    !ios ||
    !ios.bundleId ||
    !team ||
    (ios.teamId !== undefined && ios.teamId !== team)
  ) {
    throw new Error(
      'configure app.name and native.app.ios.bundleId, and supply the matching Apple team ID',
    )
  }
  const sourceInfo = join(source, 'Info.plist')
  if (
    readInfo(sourceInfo, 'CFBundleName') !== manifest.name ||
    readInfo(sourceInfo, 'CFBundleIdentifier') !== ios.bundleId
  ) {
    throw new Error(`expected the manifest-built iPhoneOS app for ${ios.bundleId}`)
  }
  return archiveBuiltIOSApp(source, output, build, team)
}

// archives a built device app from its own Info.plist, so a host that never runs
// the project's code can archive an app an isolated build returned
export function archiveBuiltIOSApp(
  source: string,
  output: string,
  build: string,
  team: string,
) {
  if (!/^[1-9]\d*$/.test(build)) throw new Error('expected a positive iOS build number')
  if (!/^[A-Z0-9]{10}$/.test(team)) throw new Error(`invalid Apple team ID ${team}`)
  const sourceInfo = join(source, 'Info.plist')
  const product = readInfo(sourceInfo, 'CFBundleName')
  const bundleId = readInfo(sourceInfo, 'CFBundleIdentifier')
  if (
    !/^[a-z][a-z0-9_]*$/i.test(product) ||
    readInfo(sourceInfo, 'CFBundleSupportedPlatforms.0') !== 'iPhoneOS'
  )
    throw new Error(
      `expected an iPhoneOS app with a plain product name, found ${product}`,
    )
  const version = readInfo(sourceInfo, 'CFBundleShortVersionString')
  assertIOSStoreReady(source)
  const readUUID = (file: string) =>
    run('xcrun', ['dwarfdump', '--uuid', file]).match(
      /^UUID: ([A-F0-9-]+) \(arm64\)/m,
    )?.[1]
  const symbols = (path: string) => {
    const uuid = readUUID(
      join(path, readInfo(join(path, 'Info.plist'), 'CFBundleExecutable')),
    )
    return { uuid, dsym: join(dirname(source), `OneNativeSymbols-${uuid}.dSYM`) }
  }
  const { uuid, dsym } = symbols(source)
  if (!uuid || !existsSync(dsym) || readUUID(dsym) !== uuid)
    throw new Error('device executable does not have its exact matching arm64 dSYM')
  const mapName = `OneJavaScriptSourceMaps-${uuid}.json`
  const sourceMap = join(dirname(source), mapName)
  if (!existsSync(sourceMap))
    throw new Error(`missing JavaScript source map: ${sourceMap}`)

  const metadata = { CFBundleVersion: build, ...appleToolchainInfo('iphoneos') }

  mkdirSync(output, { recursive: true })
  const staging = mkdtempSync(join(output, 'stage-'))
  try {
    const archive = join(staging, `${product}.xcarchive`)
    const appPath = `Applications/${product}.app`
    const app = join(archive, 'Products', appPath)
    mkdirSync(dirname(app), { recursive: true })
    cpSync(source, app, { recursive: true, verbatimSymlinks: true })
    mkdirSync(join(archive, 'dSYMs'))
    const copySymbols = (from: string, name: string) =>
      cpSync(from, join(archive, 'dSYMs', name + '.dSYM'), {
        recursive: true,
        verbatimSymlinks: true,
      })
    copySymbols(dsym, `${product}.app`)
    for (const folder of ['Frameworks', 'PlugIns']) {
      if (!existsSync(join(app, folder))) continue
      for (const name of readdirSync(join(app, folder))) {
        if (!/\.(framework|appex)$/.test(name)) continue
        // a prebuilt framework's owner keeps its symbols
        const embedded = symbols(join(app, folder, name))
        if (existsSync(embedded.dsym)) copySymbols(embedded.dsym, name)
      }
    }
    cpSync(sourceMap, join(archive, mapName))

    const plugins = join(app, 'PlugIns')
    if (existsSync(plugins)) {
      for (const plugin of readdirSync(plugins, { withFileTypes: true })) {
        if (!plugin.isDirectory() || !plugin.name.endsWith('.appex')) continue
        const extension = join(plugins, plugin.name)
        const extensionInfo = join(extension, 'Info.plist')
        for (const [key, value] of Object.entries(metadata))
          run('plutil', ['-replace', key, '-string', value, extensionInfo])
        signBundle(extension)
      }
    }
    const info = join(app, 'Info.plist')
    for (const [key, value] of Object.entries(metadata))
      run('plutil', ['-replace', key, '-string', value, info])
    signBundle(app)
    run('codesign', ['--verify', '--strict', '--deep', app])
    writePlist(join(archive, 'Info.plist'), {
      ArchiveVersion: 2,
      CreationDate: new Date(),
      Name: product,
      SchemeName: product,
      ApplicationProperties: {
        ApplicationPath: appPath,
        Architectures: ['arm64'],
        CFBundleIdentifier: bundleId,
        CFBundleShortVersionString: version,
        CFBundleVersion: build,
        SigningIdentity: 'Apple Development',
        Team: team,
      },
    })
    return archive
  } catch (error) {
    rmSync(staging, { recursive: true, force: true })
    throw error
  }
}
