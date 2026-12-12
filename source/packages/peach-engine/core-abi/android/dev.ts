import { readFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { loadOneOptions } from '@one/bundler/project-options'
import { command } from '../../../one-native-engine/src/testNative/transport'
import { androidDevApp, assembleInstalledAndroidApp } from './assemble'
import { androidABI, type AndroidRuntimeTarget } from './runtime'

export function installedAndroidDevHost(
  root: string,
  target: AndroidRuntimeTarget,
  runtimeDirectory: string,
) {
  const toolDirectory = resolve(import.meta.dirname, '../../../..')
  return {
    build: async (output: string, devURL: URL) => {
      process.env.NODE_ENV = 'development'
      process.env.ONE_PLATFORM = 'android'
      const { appPath } = await assembleInstalledAndroidApp({
        root,
        output,
        runtimeDirectory,
        toolDirectory,
        target,
        abi: readFileSync(resolve(toolDirectory, 'core-abi-version'), 'utf8').trim(),
        unsigned: false,
        devURL,
      })
      return appPath
    },
  }
}

const bootTimeout = 180_000

// the connected device or emulator, or the first emulator the SDK lists, booted
async function androidDevice(adb: string, emulator: string, device?: string) {
  const attached = (await command(adb, ['devices']))
    .split('\n')
    .slice(1)
    .map((line) => line.split('\t'))
    .filter(([, state]) => state === 'device')
    .map(([serial]) => serial)
  if (device) {
    if (!attached.includes(device)) throw new Error(`ADB has no device ${device}`)
    return device
  }
  if (attached.length > 1)
    throw new Error(`Choose a device with --device: ${attached.join(', ')}`)
  if (attached.length) return attached[0]
  const [avd] = (await command(emulator, ['-list-avds'])).split('\n').filter(Boolean)
  if (!avd)
    throw new Error('Create an Android Virtual Device in Android Studio and try again')
  console.log(`Starting Android emulator ${avd}`)
  Bun.spawn([emulator, '-avd', avd], { stdio: ['ignore', 'ignore', 'ignore'] }).unref()
  await command(adb, ['wait-for-device'], undefined, undefined, bootTimeout)
  const [serial] = (await command(adb, ['get-serialno'])).split('\n')
  const deadline = Date.now() + bootTimeout
  while (
    (await command(adb, ['-s', serial, 'shell', 'getprop', 'sys.boot_completed'])) !== '1'
  ) {
    if (Date.now() > deadline)
      throw new Error(`Android emulator ${avd} did not finish booting`)
    await Bun.sleep(1000)
  }
  return serial
}

export async function openAndroidDevHost({
  root,
  target,
  serverUrl,
  device,
  build,
}: {
  root: string
  target: AndroidRuntimeTarget
  serverUrl: URL
  device?: string
  build: (output: string, devURL: URL) => Promise<string>
}) {
  const sdk = process.env.ANDROID_HOME ?? process.env.ANDROID_SDK_ROOT
  if (!sdk) throw new Error('Set ANDROID_HOME to the Android SDK')
  const adb = join(sdk, 'platform-tools/adb')
  const serial = await androidDevice(adb, join(sdk, 'emulator/emulator'), device)
  const shell = (...args: string[]) => command(adb, ['-s', serial, 'shell', ...args])
  const abi = await shell('getprop', 'ro.product.cpu.abi')
  if (abi !== androidABI(target))
    throw new Error(
      `${serial} runs ${abi}; use --target ${abi === 'x86_64' ? 'android-x86_64' : 'android'}`,
    )
  // the app reaches the dev server on its own loopback, through the device's ADB connection
  const port = serverUrl.port || (serverUrl.protocol === 'https:' ? '443' : '80')
  await command(adb, ['-s', serial, 'reverse', `tcp:${port}`, `tcp:${port}`])
  const devURL = new URL('/native.bundle', serverUrl)
  devURL.hostname = '127.0.0.1'
  const apk = await build(join(root, '.one/native', target + '-dev'), devURL)
  const options = await loadOneOptions(root)
  const app = androidDevApp(root, options.native ? options.native.app : undefined)
  const applicationId = app.android.applicationId
  console.log('Installing on Android')
  await command(adb, ['-s', serial, 'install', '-r', apk], undefined, undefined, 120_000)
  const component = (
    await shell('cmd', 'package', 'resolve-activity', '--brief', applicationId)
  )
    .split('\n')
    .at(-1)
  if (!component?.startsWith(applicationId + '/'))
    throw new Error(`Android cannot launch ${applicationId}`)
  await shell('am', 'start', '-S', '-W', '-n', component)
  return app.displayName
}
