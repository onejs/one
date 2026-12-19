import { execFileSync } from 'node:child_process'
import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  renameSync,
  rmSync,
  statSync,
  symlinkSync,
} from 'node:fs'
import { basename, dirname, join, resolve } from 'node:path'
import { appStoreConnectKey } from '../../../one-v3/src/build/ios/appStoreConnect'
import { writePlist } from '../../../one-v3/src/build/ios/iosAppShell'
import { ensureMacAppStoreProfile } from '../../../one-v3/src/build/ios/iosProvisioning'
import { notarizeMacDmg } from './notarize'

export function codesign(args: string[]) {
  const keychain = process.env.SIGNING_KEYCHAIN
  const scope = keychain && !args.includes('-') ? ['--keychain', keychain] : []
  // runner-toolchain-platform: darwin
  execFileSync('codesign', [...scope, ...args], { stdio: 'inherit', windowsHide: true })
}

// a Developer ID release updates through Sparkle; a Mac App Store release
// updates through the store and carries no feed
export type MacRelease = {
  version: string
  buildNumber: string
  sparkle?: { feed: URL; dir: string; publicKey?: string }
  desktopChannel?: 'staging' | 'production'
}

export function macReleaseOptions(
  version: string | undefined,
  buildNumber: string | undefined,
  updateFeed: string | undefined,
  store: boolean,
  desktopChannel?: string,
  helper = false,
): MacRelease | undefined {
  if (!version && !buildNumber && !updateFeed && !store) return
  if (
    desktopChannel !== undefined &&
    desktopChannel !== 'staging' &&
    desktopChannel !== 'production'
  )
    throw new Error('PEACH_DESKTOP_CHANNEL must be staging or production')
  if (!version || !/^\d+\.\d+(\.\d+)?$/.test(version))
    throw new Error('--version requires a MAJOR.MINOR[.PATCH] version')
  const buildFormat = desktopChannel ? /^[1-9]\d*\.[1-9]\d*$/ : /^[1-9]\d*$/
  if (!buildNumber || !buildFormat.test(buildNumber))
    throw new Error(
      desktopChannel
        ? '--build-number requires a run number and attempt'
        : '--build-number requires a positive integer',
    )
  if (store || helper) {
    if (updateFeed)
      throw new Error(
        store
          ? 'a Mac App Store build has no update feed'
          : 'a helper bundle has no update feed',
      )
    return { version, buildNumber }
  }
  const feed = new URL(updateFeed ?? '')
  if (
    feed.protocol !== 'https:' ||
    feed.username ||
    feed.password ||
    feed.search ||
    feed.hash ||
    basename(feed.pathname) !== 'appcast.xml'
  ) {
    throw new Error('--update-feed requires an HTTPS appcast.xml URL')
  }
  const { ONE_SPARKLE_DIR, ONE_SPARKLE_PUBLIC_KEY } = process.env
  const publicKey = ONE_SPARKLE_PUBLIC_KEY?.trim()
  if (!ONE_SPARKLE_DIR || (!desktopChannel && !publicKey))
    throw new Error('set ONE_SPARKLE_DIR and ONE_SPARKLE_PUBLIC_KEY')
  if (publicKey && !/^[A-Za-z0-9+/]{43}=$/.test(publicKey))
    throw new Error('ONE_SPARKLE_PUBLIC_KEY must be a base64 Ed25519 public key')
  return {
    version,
    buildNumber,
    sparkle: { feed, dir: resolve(ONE_SPARKLE_DIR), publicKey },
    ...(desktopChannel && { desktopChannel }),
  }
}

// the entitlements a Mac app signs with: the requested ones plus the app and
// team identifiers its provisioning profile authorizes. a Mac App Store build
// fetches or creates its store profile when none is given.
export async function macSigningEntitlements({
  bundleId,
  appName,
  entitlements,
  profile,
  store,
  output,
}: {
  bundleId: string
  appName: string
  entitlements: string
  profile?: string
  store: boolean
  output: string
}) {
  const read = (input: Buffer | string, key: string, format: 'json' | 'raw') =>
    execFileSync('plutil', ['-extract', key, format, '-o', '-', '-'], {
      input,
      encoding: 'utf8',
      windowsHide: true,
    }).trim()
  const requested: Record<string, unknown> = JSON.parse(
    execFileSync('plutil', ['-convert', 'json', '-o', '-', entitlements], {
      encoding: 'utf8',
      windowsHide: true,
    }),
  )
  const path = profile
    ? resolve(profile)
    : store
      ? (
          await ensureMacAppStoreProfile(
            appStoreConnectKey(),
            bundleId,
            appName,
            requested,
          )
        ).path
      : undefined
  if (!path) return { entitlements, profile: undefined }
  const payload = execFileSync('security', ['cms', '-D', '-i', path], {
    encoding: 'utf8',
    windowsHide: true,
  })
  const platforms: unknown = JSON.parse(read(payload, 'Platform', 'json'))
  if (!Array.isArray(platforms) || !platforms.includes('OSX'))
    throw new Error('the provisioning profile must target macOS')
  if (!(Date.parse(read(payload, 'ExpirationDate', 'raw')) > Date.now()))
    throw new Error('the provisioning profile has expired')
  const authorized: Record<string, unknown> = JSON.parse(
    read(payload, 'Entitlements', 'json'),
  )
  const allowed = authorized['com.apple.application-identifier']
  const prefix = typeof allowed === 'string' ? allowed.split('.')[0] : ''
  const appId = prefix + '.' + bundleId
  if (!prefix || (allowed !== appId && allowed !== prefix + '.*'))
    throw new Error(`the provisioning profile must authorize ${bundleId}`)
  const signing = join(output, 'signing.entitlements')
  mkdirSync(output, { recursive: true })
  execFileSync('plutil', ['-convert', 'xml1', '-o', signing, '-'], {
    input: JSON.stringify({
      ...requested,
      'com.apple.application-identifier': appId,
      'com.apple.developer.team-identifier': read(payload, 'TeamIdentifier.0', 'raw'),
    }),
    windowsHide: true,
  })
  return { entitlements: signing, profile: path }
}

export function distributeMacApp(
  bundle: string,
  name: string,
  identity: string,
  release: MacRelease,
  packageOnly = false,
) {
  const { ONE_SPARKLE_PRIVATE_KEY_FILE } = process.env
  if (!packageOnly && !ONE_SPARKLE_PRIVATE_KEY_FILE)
    throw new Error('set ONE_SPARKLE_PRIVATE_KEY_FILE')
  const appleKey = packageOnly ? undefined : appStoreConnectKey()
  // runner-toolchain-platform: darwin
  execFileSync('codesign', ['--verify', '--deep', '--strict', bundle], {
    windowsHide: true,
  })
  const info = Bun.spawnSync(['codesign', '--display', '--verbose=4', bundle], {
    windowsHide: true,
  })
  if (
    info.exitCode !== 0 ||
    !info.stderr.toString().includes('Authority=Developer ID Application:')
  )
    throw new Error('Mac distribution requires a Developer ID Application signature')
  const { destination, stage } = releaseStage(bundle, release)
  try {
    const volume = join(stage, 'volume')
    const artifacts = join(stage, 'artifacts')
    mkdirSync(volume)
    mkdirSync(artifacts)
    const image = join(artifacts, `${name}-${release.version}-${release.buildNumber}.dmg`)
    // runner-toolchain-platform: darwin
    execFileSync('ditto', [bundle, join(volume, basename(bundle))], { windowsHide: true })
    symlinkSync('/Applications', join(volume, 'Applications'))
    // apfs needs room for copy transactions beyond the final file sizes
    const files = new Bun.Glob('**/*').scanSync({
      cwd: volume,
      dot: true,
      onlyFiles: true,
      followSymlinks: false,
    })
    let bytes = 0
    for (const path of files)
      bytes += Math.ceil(statSync(join(volume, path)).size / 4096) * 4096
    const sizeMiB = Math.ceil((bytes * 1.1) / 1024 ** 2) + 64
    // runner-toolchain-platform: darwin
    execFileSync(
      'hdiutil',
      [
        'create',
        '-srcfolder',
        volume,
        '-size',
        `${sizeMiB}m`,
        '-volname',
        name,
        '-fs',
        'APFS',
        '-format',
        'ULFO',
        image,
      ],
      { stdio: 'inherit', windowsHide: true },
    )
    codesign(['--sign', identity, '--timestamp', image])
    if (appleKey && ONE_SPARKLE_PRIVATE_KEY_FILE)
      finishMacDistribution(
        image,
        artifacts,
        release,
        appleKey,
        ONE_SPARKLE_PRIVATE_KEY_FILE,
      )
    renameSync(artifacts, destination)
    console.log(destination)
  } finally {
    rmSync(stage, { recursive: true, force: true })
  }
}

function finishMacDistribution(
  image: string,
  artifacts: string,
  release: MacRelease,
  appleKey: ReturnType<typeof appStoreConnectKey>,
  privateKeyFile: string,
) {
  if (!release.sparkle) throw new Error('a Developer ID release updates through Sparkle')
  notarizeMacDmg(image, appleKey)
  execFileSync(
    join(release.sparkle.dir, 'bin/generate_appcast'),
    [
      '--ed-key-file',
      resolve(privateKeyFile),
      '--download-url-prefix',
      new URL('.', release.sparkle.feed).href,
      '--maximum-deltas',
      '0',
      '-o',
      join(artifacts, 'appcast.xml'),
      artifacts,
    ],
    { stdio: 'inherit', windowsHide: true },
  )
}

function releaseStage(bundle: string, release: MacRelease) {
  const destination = join(dirname(bundle), 'release', release.buildNumber)
  if (existsSync(destination))
    throw new Error(`release output already exists: ${destination}`)
  mkdirSync(dirname(destination), { recursive: true })
  return { destination, stage: mkdtempSync(join(dirname(destination), '.mac-release-')) }
}

// archives the signed app with its symbols the way Xcode does, then exports it
// through Xcode, which re-signs it and wraps it in the signed installer package
// the Mac App Store takes, uploading it unless only the archive is wanted
export function distributeMacAppStore(
  bundle: string,
  name: string,
  release: MacRelease,
  profile: string,
  packageOnly = false,
) {
  const appleKey = packageOnly ? undefined : appStoreConnectKey()
  execFileSync('codesign', ['--verify', '--deep', '--strict', bundle], {
    windowsHide: true,
  })
  const info = Bun.spawnSync(['codesign', '--display', '--verbose=4', bundle], {
    windowsHide: true,
  })
  if (
    info.exitCode !== 0 ||
    !info.stderr.toString().includes('Authority=Apple Distribution:')
  )
    throw new Error('a Mac App Store build requires an Apple Distribution signature')
  const decoded = execFileSync('security', ['cms', '-D', '-i', profile], {
    windowsHide: true,
  })
  const field = (key: string) =>
    execFileSync('plutil', ['-extract', key, 'raw', '-o', '-', '-'], {
      input: decoded,
      encoding: 'utf8',
      windowsHide: true,
    }).trim()
  const team = field('TeamIdentifier.0')
  const bundleId = execFileSync(
    'plutil',
    [
      '-extract',
      'CFBundleIdentifier',
      'raw',
      '-o',
      '-',
      join(bundle, 'Contents/Info.plist'),
    ],
    { encoding: 'utf8', windowsHide: true },
  ).trim()
  const { destination, stage } = releaseStage(bundle, release)
  try {
    const archive = join(stage, `${name}.xcarchive`)
    const appPath = `Applications/${basename(bundle)}`
    mkdirSync(join(archive, 'Products/Applications'), { recursive: true })
    execFileSync('ditto', [bundle, join(archive, 'Products', appPath)], {
      windowsHide: true,
    })
    mkdirSync(join(archive, 'dSYMs'))
    const symbols = bundle + '.dSYM'
    if (existsSync(symbols))
      execFileSync('ditto', [symbols, join(archive, 'dSYMs', basename(symbols))], {
        windowsHide: true,
      })
    writePlist(join(archive, 'Info.plist'), {
      ArchiveVersion: 2,
      CreationDate: new Date(),
      Name: name,
      SchemeName: name,
      ApplicationProperties: {
        ApplicationPath: appPath,
        Architectures: ['arm64'],
        CFBundleIdentifier: bundleId,
        CFBundleShortVersionString: release.version,
        CFBundleVersion: release.buildNumber,
        SigningIdentity: 'Apple Distribution',
        Team: team,
      },
    })
    if (appleKey) {
      const options = join(stage, 'ExportOptions.plist')
      writePlist(options, {
        method: 'app-store-connect',
        destination: 'upload',
        signingStyle: 'manual',
        signingCertificate: 'Apple Distribution',
        installerSigningCertificate: '3rd Party Mac Developer Installer',
        provisioningProfiles: { [bundleId]: field('Name') },
        teamID: team,
        manageAppVersionAndBuildNumber: false,
      })
      execFileSync(
        'xcodebuild',
        [
          '-exportArchive',
          '-archivePath',
          archive,
          '-exportPath',
          join(stage, 'export'),
          '-exportOptionsPlist',
          options,
          '-authenticationKeyPath',
          appleKey.file,
          '-authenticationKeyID',
          appleKey.id,
          '-authenticationKeyIssuerID',
          appleKey.issuer,
        ],
        { stdio: 'inherit', windowsHide: true },
      )
    }
    renameSync(stage, destination)
    console.log(destination)
  } finally {
    rmSync(stage, { recursive: true, force: true })
  }
}
