import { execFileSync } from 'node:child_process'
import { existsSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { bunExecutable, bunEnvironment } from '@one/bundler/bun-process'
import { frameworkFile } from '@one/bundler/framework-files'
import {
  loadOneOptions,
  loadProjectRoutes,
  resolveAppleApp,
} from '@one/bundler/project-options'
import {
  deployIOSApp,
  loadDeviceSigning,
  signIOSDeviceApp,
} from '../../one-v3/src/build/ios/iosDevice'
import { jsonArray, jsonObject, jsonRecord, jsonString } from './json'
import { command } from './testNative/transport'
import { activeXcodeDeveloperDir } from './xcodeUiEnv'

export type AppleDevTarget = 'ios-simulator' | 'ios' | 'macos'
export type NativeDevTarget = AppleDevTarget | 'android' | 'android-x86_64'

export async function deviceServerHost(root: string) {
  const { server } = await loadOneOptions(root)
  if (server?.host && !['0.0.0.0', '::'].includes(server.host)) {
    if (['127.0.0.1', 'localhost', '::1'].includes(server.host))
      throw new Error('Set server.host to an address reachable from the iPhone')
    return server.host
  }
  const route = await command('/sbin/route', ['-n', 'get', 'default'])
  const iface = /^\s*interface:\s*(\S+)/m.exec(route)?.[1]
  if (!iface)
    throw new Error('Set server.host to the Mac’s LAN address for device development')
  return command('/usr/sbin/ipconfig', ['getifaddr', iface])
}

type Simulator = {
  deviceTypeIdentifier?: string
  name: string
  udid: string
  state: string
}

function isSimulator(value: unknown): value is Simulator {
  return (
    jsonObject(value) &&
    (value.deviceTypeIdentifier === undefined ||
      jsonString(value.deviceTypeIdentifier)) &&
    jsonString(value.name) &&
    jsonString(value.udid) &&
    jsonString(value.state)
  )
}

async function defaultSimulator() {
  const listed: unknown = JSON.parse(
    await command('xcrun', ['simctl', 'list', 'devices', 'available', '--json']),
  )
  if (
    !jsonObject(listed) ||
    !jsonRecord(listed.devices, (list): list is Simulator[] =>
      jsonArray(list, isSimulator),
    )
  )
    throw new Error('simctl returned an unexpected device list')
  const ios = Object.entries(listed.devices)
    .filter(([runtime]) => runtime.startsWith('com.apple.CoreSimulator.SimRuntime.iOS-'))
    .sort(([a], [b]) => b.localeCompare(a, 'en', { numeric: true }))
    .flatMap(([, simulators]) => simulators)
  const running = ios.find(({ state }) => state === 'Booted')
  if (running) return running.udid
  const phone = ios.find(
    ({ name, deviceTypeIdentifier }) =>
      name.startsWith('iPhone') ||
      deviceTypeIdentifier?.startsWith('com.apple.CoreSimulator.SimDeviceType.iPhone-'),
  )
  if (!phone)
    throw new Error('Install an iOS simulator runtime in Xcode Settings and try again')
  execFileSync('xcrun', ['simctl', 'bootstatus', phone.udid, '-b'], {
    stdio: 'pipe',
    timeout: 120_000,
    windowsHide: true,
  })
  const developer = activeXcodeDeveloperDir()
  const deviceHub = join(developer, '../Applications/DeviceHub.app')
  await command('open', [
    '-a',
    existsSync(deviceHub) ? deviceHub : join(developer, 'Applications/Simulator.app'),
  ])
  return phone.udid
}

function connectedIPhone() {
  const {
    result,
  }: {
    result: {
      devices: Array<{
        deviceProperties: { name: string }
        hardwareProperties: { udid: string; productType: string; reality: string }
        connectionProperties: {
          pairingState: string
          tunnelState: string
          transportType: string
        }
      }>
    }
  } = JSON.parse(
    execFileSync('xcrun', ['devicectl', 'list', 'devices', '--json-output', '-'], {
      encoding: 'utf8',
      windowsHide: true,
    }),
  )
  const phones = result.devices.filter(
    ({ hardwareProperties: hardware, connectionProperties: connection }) =>
      hardware.reality !== 'simulated' &&
      hardware.productType?.startsWith('iPhone') &&
      hardware.udid &&
      connection.pairingState === 'paired' &&
      (connection.tunnelState === 'connected' || connection.transportType === 'wired'),
  )
  if (phones.length === 1) return phones[0]!.hardwareProperties.udid
  if (!phones.length) throw new Error('Connect a paired iPhone or pass --device <udid>')
  throw new Error(
    [
      'Choose an iPhone with --device <udid>:',
      ...phones.map(
        ({ deviceProperties, hardwareProperties }) =>
          `${deviceProperties.name}  ${hardwareProperties.udid}`,
      ),
    ].join('\n'),
  )
}

export async function openAppleDevHost({
  root,
  target,
  serverUrl,
  device,
  provisioningProfile,
  build,
}: {
  root: string
  target: AppleDevTarget
  serverUrl: URL
  device?: string
  provisioningProfile?: string
  build?: (output: string, devURL: URL) => Promise<string>
}) {
  const output = join(root, '.one/native', target + '-dev')
  const devURL = new URL('/native.bundle', serverUrl)
  const options = await loadOneOptions(root)
  const manifest = options.native && options.native.app
  const ios = manifest && manifest.ios
  if (target === 'ios' && !(ios && ios.bundleId))
    throw new Error('Set native.app.ios.bundleId for device development')
  const signing =
    target === 'ios' && ios && ios.bundleId
      ? loadDeviceSigning(
          device ?? connectedIPhone(),
          ios.bundleId,
          ios.teamId,
          provisioningProfile,
        )
      : undefined

  const simulator =
    target === 'ios-simulator' ? (device ?? (await defaultSimulator())) : undefined
  let app: string
  if (build) {
    app = await build(output, devURL)
  } else {
    const abi = frameworkFile('packages/peach-engine/core-abi')
    const env = {
      ...bunEnvironment(),
      PEACH_HOST_PROJECT_ROOT: root,
      PEACH_CLOSURE_OUT: output,
    }
    if (target === 'macos') {
      const { routerRoot } = await loadProjectRoutes(root, options)
      const name = (manifest && (manifest.displayName || manifest.name)) || 'One'
      const id = (ios && ios.bundleId) || 'dev.one.core.mac'
      execFileSync(
        bunExecutable,
        [
          join(abi, 'macos/build.ts'),
          '--out',
          output,
          '--routes',
          resolve(root, routerRoot),
          '--dev-server',
          devURL.href,
          '--app-name',
          name,
          '--bundle-id',
          id,
        ],
        { env, stdio: 'inherit', windowsHide: true },
      )
      app = join(output, name + '.app')
    } else {
      execFileSync(bunExecutable, [join(abi, 'closure/build.ts'), target, 'react'], {
        env: { ...env, PEACH_HOST_DEV_SERVER: devURL.href },
        stdio: 'inherit',
        windowsHide: true,
      })
      app = join(output, target, 'PeachReactHost.app')
    }
  }
  const contents = target === 'macos' ? join(app, 'Contents') : app
  const bundleId = await command('plutil', [
    '-extract',
    'CFBundleIdentifier',
    'raw',
    join(contents, 'Info.plist'),
  ])
  if (target === 'macos') {
    const child = Bun.spawn([join(contents, 'MacOS/One')], {
      stdio: ['ignore', 'inherit', 'inherit'],
      windowsHide: true,
    })
    process.once('exit', () => child.kill())
  } else if (signing) {
    const signed = signIOSDeviceApp(app, join(output, 'signed'), '1', signing)
    await deployIOSApp(signed, bundleId, signing.device)
  } else if (simulator) {
    console.log('Installing on iOS Simulator')
    await command(
      'xcrun',
      ['simctl', 'install', simulator, app],
      undefined,
      undefined,
      120_000,
    )
    await command('xcrun', [
      'simctl',
      'launch',
      '--terminate-running-process',
      simulator,
      bundleId,
    ])
  }
  return resolveAppleApp(root, manifest || undefined).displayName
}
