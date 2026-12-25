import { createHash } from 'node:crypto'
import { existsSync, readFileSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { loadOneOptions } from '@one/bundler/project-options'
import { command } from '../../../one-native-engine/src/testNative/transport'
import { androidApp, assembleInstalledAndroidApp } from './assemble'
import { startEmulator } from './emulator'
import { sdkTools } from './package-apk'
import { androidABI, type AndroidRuntimeTarget } from './runtime'
import { androidBunNdk, androidEmulator, requireJdk } from './sdk'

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
  const listed = (await command(adb, ['devices']))
    .split(/\r?\n/)
    .slice(1)
    .map((line) => line.split('\t'))
  const locked = listed.find(([, state]) => state === 'unauthorized')
  const attached = listed
    .filter(([, state]) => state === 'device')
    .map(([serial]) => serial)
  if (device) {
    if (!attached.includes(device)) throw new Error(`ADB has no device ${device}`)
    return device
  }
  if (attached.length > 1)
    throw new Error(`Choose a device with --device: ${attached.join(', ')}`)
  if (attached.length) return attached[0]
  if (locked) throw new Error(`Unlock ${locked[0]}, allow USB debugging, and try again`)
  if (!existsSync(emulator))
    throw new Error(
      'Connect a phone with USB debugging on, or install the Android Emulator and create a virtual device in Android Studio',
    )
  const [avd] = (await command(emulator, ['-list-avds'])).split(/\r?\n/).filter(Boolean)
  if (!avd)
    throw new Error('Create an Android Virtual Device in Android Studio and try again')
  console.log(`Starting Android emulator ${avd}`)
  const booting = startEmulator(emulator, avd)
  await Promise.race([
    command(adb, ['wait-for-device'], undefined, undefined, bootTimeout),
    booting.exited.then(() => {
      throw new Error(
        `Android emulator ${avd} stopped before it booted. To see why, run:\n  ${emulator} -avd ${avd}`,
      )
    }),
  ])
  const [serial] = (await command(adb, ['get-serialno'])).split(/\r?\n/)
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

// the device's ABI picks the runtime, so --target android runs on a phone and an emulator alike
export async function openAndroidDevHost({
  root,
  serverUrl,
  device,
  build,
}: {
  root: string
  serverUrl: URL
  device?: string
  build: (target: AndroidRuntimeTarget, output: string, devURL: URL) => Promise<string>
}) {
  // name every missing piece before booting an emulator or downloading the runtime
  requireJdk()
  const { sdk } = sdkTools(37, process.env.ANDROID_NDK_ROOT ? undefined : androidBunNdk, [
    'platform-tools',
  ])
  const adb = join(sdk, 'platform-tools/adb')
  const serial = await androidDevice(adb, androidEmulator(sdk), device)
  const shell = (...args: string[]) => command(adb, ['-s', serial, 'shell', ...args])
  const abi = await shell('getprop', 'ro.product.cpu.abi')
  const targets: AndroidRuntimeTarget[] = ['android', 'android-x86_64']
  const target = targets.find((candidate) => androidABI(candidate) === abi)
  if (!target)
    throw new Error(`One runs on arm64-v8a and x86_64 Android; ${serial} runs ${abi}`)
  // the app reaches the dev server on its own loopback, through the device's ADB connection
  const port = serverUrl.port || (serverUrl.protocol === 'https:' ? '443' : '80')
  await command(adb, ['-s', serial, 'reverse', `tcp:${port}`, `tcp:${port}`])
  const devURL = new URL('/native.bundle', serverUrl)
  devURL.hostname = '127.0.0.1'
  const apk = await build(target, join(root, '.one/native', target + '-dev'), devURL)
  const options = await loadOneOptions(root)
  const app = androidApp(root, options.native ? options.native.app : undefined)
  const applicationId = app.android.applicationId
  const installedUpdateTime = async () => {
    const dump = await shell('dumpsys', 'package', applicationId).catch(() => '')
    return /lastUpdateTime=([^\r\n]+)/.exec(dump)?.[1]?.trim() ?? ''
  }
  const apkDigest = createHash('sha256').update(readFileSync(apk)).digest('hex')
  const receiptFile = join(
    root,
    '.one/native',
    target + '-dev',
    `installed-${serial.replace(/[^a-zA-Z0-9._-]/g, '_')}.json`,
  )
  let previous:
    | { applicationId?: string; apkDigest?: string; lastUpdateTime?: string }
    | undefined
  if (existsSync(receiptFile)) {
    try {
      previous = JSON.parse(readFileSync(receiptFile, 'utf8'))
    } catch {
      previous = undefined
    }
  }
  const currentUpdateTime = await installedUpdateTime()
  const upToDate = Boolean(
    currentUpdateTime &&
    previous?.applicationId === applicationId &&
    previous.apkDigest === apkDigest &&
    previous.lastUpdateTime === currentUpdateTime,
  )
  if (!upToDate) {
    console.log('Installing on Android')
    try {
      await command(
        adb,
        ['-s', serial, 'install', '-r', apk],
        undefined,
        undefined,
        120_000,
      )
    } catch (error) {
      if (
        !(
          error instanceof Error &&
          error.message.includes('INSTALL_FAILED_UPDATE_INCOMPATIBLE')
        )
      )
        throw error
      throw new Error(
        `${serial} has ${applicationId} installed under another signing key. Remove it, which deletes its data, and run one dev again:\n  adb -s ${serial} uninstall ${applicationId}`,
      )
    }
    const updatedTime = await installedUpdateTime()
    if (updatedTime) {
      writeFileSync(
        receiptFile,
        JSON.stringify({ applicationId, apkDigest, lastUpdateTime: updatedTime }) + '\n',
      )
    }
  }
  const component = (
    await shell('cmd', 'package', 'resolve-activity', '--brief', applicationId)
  )
    .split(/\r?\n/)
    .at(-1)
  if (!component?.startsWith(applicationId + '/'))
    throw new Error(`Android cannot launch ${applicationId}`)
  await shell('am', 'start', ...(upToDate ? [] : ['-S']), '-W', '-n', component)
  return app.displayName
}
