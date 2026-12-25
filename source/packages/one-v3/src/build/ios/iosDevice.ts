import { execFileSync, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  copyFileSync,
  existsSync,
  lstatSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  readlinkSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { basename, join, relative, resolve } from 'node:path'
import { setTimeout } from 'node:timers/promises'
import {
  decodeProfile,
  localSigningIdentities,
  profileCertificateFingerprints,
  profileDirectory,
} from './iosProvisioning'

const extendedAddressing = 'com.apple.developer.kernel.extended-virtual-addressing'

function signedCodeKey(path: string, identity: string, framework: boolean) {
  const files = framework
    ? readdirSync(path, { recursive: true, withFileTypes: true })
        .filter((file) => !file.isDirectory())
        .map((file) => join(file.parentPath, file.name))
        .sort()
    : [path]
  const hash = createHash('sha256').update(identity)
  for (const file of files) {
    const stat = lstatSync(file)
    const link = stat.isSymbolicLink()
    const bytes = link ? Buffer.from(readlinkSync(file)) : readFileSync(file)
    hash
      .update(JSON.stringify([relative(path, file), stat.mode, bytes.length]))
      .update(bytes)
  }
  return hash.digest('hex')
}

type DeviceSigning = {
  device: string
  bundleId: string
  team: string
  profile: string
  identity: string
  debuggable: boolean
  extendedAddressing: boolean
  appGroups: string[]
}

function installedProfiles() {
  const xcode = join(homedir(), 'Library/Developer/Xcode/UserData/Provisioning Profiles')
  return [xcode, profileDirectory].flatMap((directory) =>
    existsSync(directory)
      ? readdirSync(directory)
          .filter((file) => file.endsWith('.mobileprovision'))
          .map((file) => join(directory, file))
      : [],
  )
}

export function loadDeviceSigning(
  device: string,
  bundleId: string,
  requestedTeam?: string,
  path?: string,
): DeviceSigning {
  const misses: string[] = []
  const matches = (path ? [resolve(path)] : installedProfiles()).flatMap((profile) => {
    try {
      const { extract, devices, entitlements } = decodeProfile(readFileSync(profile))
      const team = extract('TeamIdentifier.0')
      const name = extract('Name')
      const expiry = extract('ExpirationDate')
      const expires = Date.parse(expiry)
      const appId = String(entitlements['application-identifier'])
      const pattern = appId.slice(appId.indexOf('.') + 1)
      const exact = appId === `${team}.${bundleId}`
      const wildcard =
        appId.endsWith('*') && `${team}.${bundleId}`.startsWith(appId.slice(0, -1))
      const debuggable = entitlements['get-task-allow'] === true
      const reasons = []
      if (!path && !debuggable) reasons.push('not a development profile')
      if (!(expires > Date.now())) reasons.push(`expired ${expiry.slice(0, 10)}`)
      if (requestedTeam && team !== requestedTeam) reasons.push(`team ${team}`)
      if (!exact && !wildcard) reasons.push(`app ID ${pattern}`)
      if (![...devices].some((id) => id.toLowerCase() === device.toLowerCase()))
        reasons.push("doesn't include this iPhone")
      if (reasons.length) {
        misses.push(`${name}: ${reasons.join(', ')}`)
        return []
      }
      return [
        {
          profile,
          extract,
          team,
          name,
          expires,
          exact,
          debuggable,
          extendedAddressing: entitlements[extendedAddressing] === true,
          appGroups: [entitlements['com.apple.security.application-groups'] ?? []].flat(),
        },
      ]
    } catch {
      misses.push(`${basename(profile)}: unreadable provisioning profile`)
      return []
    }
  })
  matches.sort((a, b) => Number(b.exact) - Number(a.exact) || b.expires - a.expires)
  const chosen = matches[0]
  if (!chosen)
    throw new Error(
      [
        `No matching provisioning profile for ${bundleId} on ${device}.`,
        ...misses,
        `Sign in with your Apple account and open ${bundleId} once in Xcode with automatic signing enabled.`,
      ].join('\n'),
    )
  const { profile, team, name, expires, extract, debuggable } = chosen
  if (!path)
    console.log(
      `Using ${name} for ${bundleId} (expires ${new Date(expires).toISOString().slice(0, 10)})` +
        (matches.length > 1 ? '. Override with --provisioning-profile <file>.' : ''),
    )
  const localIdentities = localSigningIdentities()
  const identity = profileCertificateFingerprints(extract).find((hash) =>
    localIdentities.has(hash),
  )
  if (!identity) throw new Error(`${name} has no signing identity in the local Keychain`)
  return {
    device,
    bundleId,
    team,
    profile,
    identity,
    debuggable,
    extendedAddressing: chosen.extendedAddressing,
    appGroups: chosen.appGroups.map(String),
  }
}

// signs an app or extension bundle in place with its profile, keeping the entitlements
// it was built with under the profile's team
function signBundle(bundle: string, signing: DeviceSigning, entitlements: string) {
  const { bundleId, team, identity, profile, debuggable } = signing
  const current = execFileSync(
    'codesign',
    ['-d', '--entitlements', '-', '--xml', bundle],
    {
      stdio: ['ignore', 'pipe', 'ignore'],
      windowsHide: true,
    },
  )
  writeFileSync(
    entitlements,
    current.length ? current : '<plist version="1.0"><dict/></plist>',
  )
  const groups = spawnSync(
    'plutil',
    [
      '-extract',
      'com\\.apple\\.security\\.application-groups',
      'json',
      '-o',
      '-',
      entitlements,
    ],
    { encoding: 'utf8', windowsHide: true },
  )
  const missing = groups.status
    ? []
    : [JSON.parse(groups.stdout)]
        .flat()
        .map(String)
        .filter((group) => !signing.appGroups.includes(group))
  if (missing.length)
    throw new Error(
      `The provisioning profile for ${bundleId} does not include the App Group ${missing.join(', ')}`,
    )
  execFileSync(
    'plutil',
    [
      '-replace',
      'application-identifier',
      '-string',
      `${team}.${bundleId}`,
      entitlements,
    ],
    { windowsHide: true },
  )
  execFileSync(
    'plutil',
    [
      '-replace',
      'com\\.apple\\.developer\\.team-identifier',
      '-string',
      team,
      entitlements,
    ],
    { windowsHide: true },
  )
  execFileSync(
    'plutil',
    ['-replace', 'get-task-allow', '-bool', String(debuggable), entitlements],
    { windowsHide: true },
  )
  const addressingKey = extendedAddressing.replaceAll('.', '\\.')
  if (
    !signing.extendedAddressing &&
    spawnSync('plutil', ['-extract', addressingKey, 'raw', entitlements], {
      windowsHide: true,
    }).status === 0
  )
    execFileSync('plutil', ['-remove', addressingKey, entitlements], {
      windowsHide: true,
    })
  copyFileSync(profile, join(bundle, 'embedded.mobileprovision'))
  execFileSync(
    'codesign',
    [
      '--force',
      '--sign',
      identity,
      '--entitlements',
      entitlements,
      '--generate-entitlement-der',
      bundle,
    ],
    { windowsHide: true },
  )
}

export function signIOSDeviceApp(
  source: string,
  output: string,
  build: string,
  signing: DeviceSigning,
) {
  const { bundleId, identity } = signing
  const info = join(source, 'Info.plist')
  const readInfo = (key: string) =>
    execFileSync('plutil', ['-extract', key, 'raw', '-o', '-', info], {
      encoding: 'utf8',
      windowsHide: true,
    }).trim()
  if (
    readInfo('CFBundleIdentifier') !== bundleId ||
    readInfo('CFBundleSupportedPlatforms.0') !== 'iPhoneOS'
  )
    throw new Error(`expected the manifest-built iPhoneOS app for ${bundleId}`)

  mkdirSync(output, { recursive: true })
  const staging = mkdtempSync(join(output, 'device-'))
  const app = join(staging, `${bundleId}.app`)
  const destination = join(output, `${bundleId}.app`)
  try {
    const entitlements = join(staging, 'App.entitlements')
    execFileSync('/bin/cp', ['-cRpH', source, app], { windowsHide: true })
    // each extension signs with the profile for its own bundle ID, before the app that contains it
    const plugins = join(app, 'PlugIns')
    for (const plugin of existsSync(plugins) ? readdirSync(plugins) : []) {
      if (!plugin.endsWith('.appex')) continue
      const extension = join(plugins, plugin)
      const extensionId = execFileSync(
        'plutil',
        [
          '-extract',
          'CFBundleIdentifier',
          'raw',
          '-o',
          '-',
          join(extension, 'Info.plist'),
        ],
        { encoding: 'utf8', windowsHide: true },
      ).trim()
      signBundle(
        extension,
        loadDeviceSigning(signing.device, extensionId, signing.team),
        entitlements,
      )
    }
    execFileSync(
      'plutil',
      ['-replace', 'CFBundleVersion', '-string', build, join(app, 'Info.plist')],
      { windowsHide: true },
    )
    const frameworks = join(app, 'Frameworks')
    if (existsSync(frameworks)) {
      for (const file of readdirSync(frameworks)) {
        const framework = file.endsWith('.framework')
        if (!framework && !file.endsWith('.dylib')) continue
        const path = join(frameworks, file)
        if (lstatSync(path).isSymbolicLink()) {
          execFileSync('codesign', ['--force', '--sign', identity, path], {
            windowsHide: true,
          })
          continue
        }
        const cache = join(
          output,
          'device-frameworks',
          signedCodeKey(path, identity, framework),
        )
        const cached = join(cache, file)
        if (existsSync(cached)) {
          rmSync(path, { recursive: true })
          execFileSync('/bin/cp', ['-cRp', cached, path], { windowsHide: true })
          continue
        }
        execFileSync('codesign', ['--force', '--sign', identity, path], {
          windowsHide: true,
        })
        mkdirSync(cache, { recursive: true })
        const staged = join(staging, file)
        execFileSync('/bin/cp', ['-cRp', path, staged], { windowsHide: true })
        try {
          renameSync(staged, cached)
        } catch (error) {
          if (!existsSync(cached)) throw error
        }
      }
    }
    signBundle(app, signing, entitlements)
    execFileSync('codesign', ['--verify', '--deep', '--strict', app], {
      windowsHide: true,
    })
    rmSync(destination, { recursive: true, force: true })
    renameSync(app, destination)
    return destination
  } finally {
    rmSync(staging, { recursive: true, force: true })
  }
}

export async function deployIOSApp(app: string, bundleId: string, device: string) {
  execFileSync(
    'xcrun',
    [
      'devicectl',
      'device',
      'install',
      'app',
      '--device',
      device,
      '--timeout',
      '120',
      app,
    ],
    { stdio: 'inherit', windowsHide: true },
  )
  const query = (args: string[]) =>
    JSON.parse(
      execFileSync('xcrun', ['devicectl', 'device', ...args, '--json-output', '-'], {
        encoding: 'utf8',
        stdio: ['ignore', 'pipe', 'inherit'],
        windowsHide: true,
      }),
    ).result
  const pid: unknown = query([
    'process',
    'launch',
    '--device',
    device,
    '--terminate-existing',
    '--timeout',
    '20',
    bundleId,
  ]).process?.processIdentifier
  if (typeof pid !== 'number' || !Number.isSafeInteger(pid) || pid <= 0)
    throw new Error(`CoreDevice did not return a process ID for ${bundleId}`)

  await setTimeout(5000)
  const { runningProcesses } = query([
    'info',
    'processes',
    '--device',
    device,
    '--timeout',
    '20',
    '--filter',
    `processIdentifier == ${pid}`,
  ])
  if (!Array.isArray(runningProcesses) || !runningProcesses.length)
    throw new Error(`${bundleId} exited during startup`)
}
