import { existsSync } from 'node:fs'
import { defaultAndroidSdk } from '../../../peachsim/src/android-sdk.ts'

export function androidSdk() {
  const sdk =
    process.env.ANDROID_HOME || process.env.ANDROID_SDK_ROOT || defaultAndroidSdk()
  if (!existsSync(sdk))
    throw new Error(
      `No Android SDK at ${sdk}. Install it with Android Studio, or set ANDROID_HOME to it.`,
    )
  return sdk
}
