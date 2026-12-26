import { homedir } from 'node:os'
import { join } from 'node:path'

export type AndroidHost = {
  readonly platform: NodeJS.Platform
  readonly environment: Readonly<Record<string, string | undefined>>
}

// where Android Studio installs the SDK on each host, unless a variable names it
export function androidSdkLocation(
  { platform, environment, home }: AndroidHost & { readonly home: string } = {
    platform: process.platform,
    environment: process.env,
    home: process.env.HOME || homedir(),
  },
) {
  if (environment.ANDROID_HOME) return environment.ANDROID_HOME
  if (environment.ANDROID_SDK_ROOT) return environment.ANDROID_SDK_ROOT
  if (platform === 'darwin') return join(home, 'Library/Android/sdk')
  if (platform === 'win32')
    return join(environment.LOCALAPPDATA ?? join(home, 'AppData/Local'), 'Android/Sdk')
  return join(home, 'Android/Sdk')
}

export function executable(path: string, platform: NodeJS.Platform) {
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
