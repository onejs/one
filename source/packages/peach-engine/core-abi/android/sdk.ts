import { spawnSync } from 'node:child_process'
import { existsSync } from 'node:fs'
import { homedir } from 'node:os'
import { delimiter, join } from 'node:path'

export const androidBuildToolsVersion = '37.0.0'

type AndroidHost = {
  readonly platform: NodeJS.Platform
  readonly environment: Readonly<Record<string, string | undefined>>
  readonly home: string
}

// where Android Studio installs the SDK on each host, unless a variable names it
export function androidSdkLocation({ platform, environment, home }: AndroidHost) {
  if (environment.ANDROID_HOME) return environment.ANDROID_HOME
  if (environment.ANDROID_SDK_ROOT) return environment.ANDROID_SDK_ROOT
  if (platform === 'darwin') return join(home, 'Library/Android/sdk')
  if (platform === 'win32')
    return join(environment.LOCALAPPDATA ?? join(home, 'AppData/Local'), 'Android/Sdk')
  return join(home, 'Android/Sdk')
}

export const androidBunNdk = '27.1.12297006'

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

export function androidEmulator(
  sdk: string,
  platform: NodeJS.Platform = process.platform,
) {
  return join(sdk, 'emulator', platform === 'win32' ? 'emulator.exe' : 'emulator')
}

// the build tools a build runs, named as the host's SDK ships them: Windows ships the native
// ones as .exe, and the Java ones run as jars on every host, as their wrappers run them
export function androidBuildTools(
  sdk: string,
  platform: NodeJS.Platform = process.platform,
) {
  const directory = join(sdk, 'build-tools', androidBuildToolsVersion)
  const native = (name: string) =>
    join(directory, platform === 'win32' ? name + '.exe' : name)
  return {
    directory,
    aapt2: native('aapt2'),
    zipalign: native('zipalign'),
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
  return join(
    androidNdkToolchain(ndk, platform),
    'bin',
    platform === 'win32' ? name + '.exe' : name,
  )
}

export type AndroidArch = 'aarch64' | 'x86_64'

// the NDK's clang for one Android target. its per-target compilers are scripts, which Windows runs
// only through a shell, so each compile and link starts clang itself and names the target
export function androidClang(
  ndk: string,
  arch: AndroidArch,
  platform: NodeJS.Platform = process.platform,
) {
  return {
    cc: androidNdkTool(ndk, 'clang', platform),
    cxx: androidNdkTool(ndk, 'clang++', platform),
    target: `--target=${arch}-linux-android29`,
  }
}

export type AndroidClang = ReturnType<typeof androidClang>

// the packager runs java and javac from JAVA_HOME when it is set, as gradle does
export function requireJdk() {
  const home = process.env.JAVA_HOME
  if (home) process.env.PATH = join(home, 'bin') + delimiter + process.env.PATH
  if (
    spawnSync('javac', ['-version'], { stdio: 'ignore', windowsHide: true }).status !== 0
  )
    throw new Error(
      'No JDK found. Install JDK 17 or 21, then put it on your PATH or set JAVA_HOME to it.',
    )
}
