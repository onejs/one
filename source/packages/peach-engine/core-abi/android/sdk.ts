import { spawnSync } from 'node:child_process'
import { existsSync, readdirSync } from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'
import type { AndroidRuntimeTarget } from './runtime'

export const androidBuildToolsVersion = '37.0.0'

export type AndroidHost = {
  readonly platform: NodeJS.Platform
  readonly environment: Readonly<Record<string, string | undefined>>
}

// where Android Studio installs the SDK on each host, unless a variable names it
export function androidSdkLocation({
  platform,
  environment,
  home,
}: AndroidHost & { readonly home: string }) {
  if (environment.ANDROID_HOME) return environment.ANDROID_HOME
  if (environment.ANDROID_SDK_ROOT) return environment.ANDROID_SDK_ROOT
  if (platform === 'darwin') return join(home, 'Library/Android/sdk')
  if (platform === 'win32')
    return join(environment.LOCALAPPDATA ?? join(home, 'AppData/Local'), 'Android/Sdk')
  return join(home, 'Android/Sdk')
}

export const androidBunNdk = '27.1.12297006'
export const androidNdkApi = 29

export function androidSdk() {
  const sdk = androidSdkLocation({
    platform: process.platform,
    environment: process.env,
    home: process.env.HOME || homedir(),
  })
  if (!existsSync(sdk))
    throw new Error(
      `No Android SDK at ${sdk}. Install it with Android Studio, or set ANDROID_HOME to it.`,
    )
  return sdk
}

function executable(path: string, platform: NodeJS.Platform) {
  return platform === 'win32' ? path + '.exe' : path
}

export function androidDevTools(
  sdk: string,
  platform: NodeJS.Platform = process.platform,
) {
  return {
    adb: executable(join(sdk, 'platform-tools/adb'), platform),
    emulator: executable(join(sdk, 'emulator/emulator'), platform),
  }
}

// the build tools a build runs, named as the host's SDK ships them: Windows ships the native
// ones as .exe, and the Java ones run as jars on every host, as their wrappers run them
export function androidBuildTools(
  sdk: string,
  platform: NodeJS.Platform = process.platform,
) {
  const directory = join(sdk, 'build-tools', androidBuildToolsVersion)
  return {
    directory,
    aapt2: executable(join(directory, 'aapt2'), platform),
    zipalign: executable(join(directory, 'zipalign'), platform),
    d8: join(directory, 'lib', 'd8.jar'),
    apksigner: join(directory, 'lib', 'apksigner.jar'),
  }
}

export type AndroidBuildTools = ReturnType<typeof androidBuildTools>

const ndkHosts: Readonly<Partial<Record<NodeJS.Platform, string>>> = {
  // one universal toolchain, under its x86_64 name, serves both Mac architectures
  darwin: 'darwin-x86_64',
  linux: 'linux-x86_64',
  win32: 'windows-x86_64',
}

// the LLVM toolchain an NDK ships for the host it runs on
export function androidNdkToolchain(
  ndk: string,
  platform: NodeJS.Platform = process.platform,
) {
  const host = ndkHosts[platform]
  if (!host) throw new Error(`The Android NDK ships no toolchain for ${platform}`)
  return join(ndk, 'toolchains/llvm/prebuilt', host)
}

export function androidNdkTool(
  ndk: string,
  name: string,
  platform: NodeJS.Platform = process.platform,
) {
  return executable(join(androidNdkToolchain(ndk, platform), 'bin', name), platform)
}

// the NDK's clang for one Android target. its per-target compilers are scripts, which Windows runs
// only through a shell, so each compile and link starts clang itself and names the target
export function androidClang(
  ndk: string,
  target: AndroidRuntimeTarget,
  platform: NodeJS.Platform = process.platform,
) {
  const arch = target === 'android' ? 'aarch64' : 'x86_64'
  return {
    cc: androidNdkTool(ndk, 'clang', platform),
    cxx: androidNdkTool(ndk, 'clang++', platform),
    ar: androidNdkTool(ndk, 'llvm-ar', platform),
    target: `--target=${arch}-linux-android${androidNdkApi}`,
  }
}

export type AndroidClang = ReturnType<typeof androidClang>

// check the files the build will open, since an interrupted SDK update leaves directories behind
export function sdkTools(
  compileSdk: number,
  { ndk: version, device }: { ndk?: string; device?: boolean } = {},
) {
  const sdk = androidSdk()
  const tools = androidBuildTools(sdk)
  const { adb, emulator } = androidDevTools(sdk)
  const platform = `android-${compileSdk === 37 ? '37.0' : compileSdk}`
  const api = join(sdk, 'platforms', platform, 'android.jar')
  const ndk = process.env.ANDROID_NDK_ROOT || join(sdk, 'ndk', version ?? androidBunNdk)
  const strip = androidNdkTool(ndk, 'llvm-strip')
  const cli = join(sdk, 'cmdline-tools')
  const manifestTools = existsSync(cli)
    ? readdirSync(cli)
        .sort((a, b) => b.localeCompare(a, 'en', { numeric: true }))
        .map((name) => [
          join(cli, name, 'lib/apkanalyzer-classpath.jar'),
          join(cli, name, 'lib/build-system/manifest-merger/tools.manifest-merger.jar'),
        ])
        .find((files) => files.every(existsSync))
    : undefined
  const missing = []
  if (!manifestTools) missing.push('cmdline-tools;latest')
  if (!Object.values(tools).every(existsSync))
    missing.push(`build-tools;${androidBuildToolsVersion}`)
  if (!existsSync(api)) missing.push(`platforms;${platform}`)
  if (version && !existsSync(strip)) {
    if (process.env.ANDROID_NDK_ROOT)
      throw new Error(
        `Missing Android NDK tool ${strip}. Set ANDROID_NDK_ROOT to an installed NDK or install ndk;${version} and unset ANDROID_NDK_ROOT.`,
      )
    missing.push(`ndk;${version}`)
  }
  if (device && !existsSync(adb)) missing.push('platform-tools')
  if (!manifestTools || missing.length)
    throw new Error(
      `Install these Android SDK packages from Android Studio's SDK Manager, or run:\n  sdkmanager ${missing.map((name) => `"${name}"`).join(' ')}`,
    )
  return { sdk, manifestTools, tools, api, adb, emulator, ndk, strip }
}

export function jdkTool(
  name: 'java' | 'javac' | 'jar' | 'keytool' | 'jarsigner',
  { platform, environment }: AndroidHost = {
    platform: process.platform,
    environment: process.env,
  },
) {
  const home = environment.JAVA_HOME
  return executable(home ? join(home, 'bin', name) : name, platform)
}

export function requireJdk() {
  const compiler = jdkTool('javac')
  const result = spawnSync(compiler, ['-version'], { stdio: 'ignore', windowsHide: true })
  if (result.status !== 0)
    throw new Error(
      `Could not run ${compiler}. Install JDK 17 or 21, then set JAVA_HOME to it or unset JAVA_HOME to use PATH.`,
    )
}
