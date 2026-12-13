import { existsSync } from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'

export function androidSdk() {
  const sdk =
    process.env.ANDROID_HOME ||
    process.env.ANDROID_SDK_ROOT ||
    join(homedir(), process.platform === 'darwin' ? 'Library/Android/sdk' : 'Android/Sdk')
  if (!existsSync(sdk))
    throw new Error(
      `No Android SDK at ${sdk}. Install it with Android Studio, or set ANDROID_HOME to it.`,
    )
  return sdk
}
