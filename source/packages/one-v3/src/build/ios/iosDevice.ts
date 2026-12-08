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
import { join, relative, resolve } from 'node:path'
import { setTimeout } from 'node:timers/promises'
import { localSigningIdentities, profileCertificateFingerprints } from './iosProvisioning'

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
}

export function loadDeviceSigning(
  device: string,
  bundleId: string,
  team: string,
  path: string,
) {
  const profile = resolve(path)
  const plist = execFileSync('security', ['cms', '-D', '-i', profile])
  const read = (key: string, format = 'raw') =>
    execFileSync('plutil', ['-extract', key, format, '-o', '-', '--', '-'], {
      input: plist,
      encoding: 'utf8',
    }).trim()
  const permits = (pattern: string, value: string) =>
    pattern.endsWith('*') ? value.startsWith(pattern.slice(0, -1)) : value === pattern
  if (
    read('TeamIdentifier.0') !== team ||
    !permits(read('Entitlements.application-identifier'), `${team}.${bundleId}`) ||
    !(Date.parse(read('ExpirationDate')) > Date.now())
  ) {
    throw new Error(
      'the provisioning profile must be current and cover the selected team and bundle ID',
    )
  }
  const devices: string[] = JSON.parse(read('ProvisionedDevices', 'json'))
  if (!devices.some((udid) => udid.toLowerCase() === device.toLowerCase()))
    throw new Error('the target UDID is missing from the provisioning profile')
  const localIdentities = localSigningIdentities()
  const identity = profileCertificateFingerprints(read).find((hash) =>
    localIdentities.has(hash),
  )
  if (!identity)
    throw new Error(
      'the provisioning profile has no signing identity in the local Keychain',
    )
  const allowedEntitlements: Record<string, unknown> = JSON.parse(
    read('Entitlements', 'json'),
  )
  return {
    device,
    bundleId,
    team,
    profile,
    identity,
    debuggable: allowedEntitlements['get-task-allow'] === true,
    extendedAddressing: allowedEntitlements[extendedAddressing] === true,
  }
}

export function signIOSDeviceApp(
  source: string,
  output: string,
  build: string,
  signing: DeviceSigning,
) {
  const { bundleId, team, identity, profile, debuggable } = signing
  const info = join(source, 'Info.plist')
  const readInfo = (key: string) =>
    execFileSync('plutil', ['-extract', key, 'raw', '-o', '-', info], {
      encoding: 'utf8',
    }).trim()
  if (
    readInfo('CFBundleIdentifier') !== bundleId ||
    readInfo('CFBundleSupportedPlatforms.0') !== 'iPhoneOS'
  )
    throw new Error(`expected the manifest-built iPhoneOS app for ${bundleId}`)
  const plugins = join(source, 'PlugIns')
  if (
    existsSync(plugins) &&
    readdirSync(plugins).some((plugin) => plugin.endsWith('.appex'))
  )
    throw new Error('direct installation requires provisioning for each app extension')

  mkdirSync(output, { recursive: true })
  const staging = mkdtempSync(join(output, 'device-'))
  const app = join(staging, `${bundleId}.app`)
  const destination = join(output, `${bundleId}.app`)
  try {
    const entitlements = join(staging, 'App.entitlements')
    const currentEntitlements = execFileSync(
      'codesign',
      ['-d', '--entitlements', '-', '--xml', source],
      {
        stdio: ['ignore', 'pipe', 'ignore'],
      },
    )
    writeFileSync(
      entitlements,
      currentEntitlements.length
        ? currentEntitlements
        : '<plist version="1.0"><dict/></plist>',
    )
    execFileSync('plutil', [
      '-replace',
      'application-identifier',
      '-string',
      `${team}.${bundleId}`,
      entitlements,
    ])
    execFileSync('plutil', [
      '-replace',
      'com\\.apple\\.developer\\.team-identifier',
      '-string',
      team,
      entitlements,
    ])
    execFileSync('plutil', [
      '-replace',
      'get-task-allow',
      '-bool',
      String(debuggable),
      entitlements,
    ])
    const addressingKey = extendedAddressing.replaceAll('.', '\\.')
    if (
      !signing.extendedAddressing &&
      spawnSync('plutil', ['-extract', addressingKey, 'raw', entitlements]).status === 0
    ) {
      execFileSync('plutil', ['-remove', addressingKey, entitlements])
    }

    execFileSync('/bin/cp', ['-cRpH', source, app])
    copyFileSync(profile, join(app, 'embedded.mobileprovision'))
    execFileSync('plutil', [
      '-replace',
      'CFBundleVersion',
      '-string',
      build,
      join(app, 'Info.plist'),
    ])
    const frameworks = join(app, 'Frameworks')
    if (existsSync(frameworks)) {
      for (const file of readdirSync(frameworks)) {
        const framework = file.endsWith('.framework')
        if (!framework && !file.endsWith('.dylib')) continue
        const path = join(frameworks, file)
        if (lstatSync(path).isSymbolicLink()) {
          execFileSync('codesign', ['--force', '--sign', identity, path])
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
          execFileSync('/bin/cp', ['-cRp', cached, path])
          continue
        }
        execFileSync('codesign', ['--force', '--sign', identity, path])
        mkdirSync(cache, { recursive: true })
        const staged = join(staging, file)
        execFileSync('/bin/cp', ['-cRp', path, staged])
        try {
          renameSync(staged, cached)
        } catch (error) {
          if (!existsSync(cached)) throw error
        }
      }
    }
    execFileSync('codesign', [
      '--force',
      '--sign',
      identity,
      '--entitlements',
      entitlements,
      '--generate-entitlement-der',
      app,
    ])
    execFileSync('codesign', ['--verify', '--deep', '--strict', app])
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
    { stdio: 'inherit' },
  )
  const query = (args: string[]) =>
    JSON.parse(
      execFileSync('xcrun', ['devicectl', 'device', ...args, '--json-output', '-'], {
        encoding: 'utf8',
        stdio: ['ignore', 'pipe', 'inherit'],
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
