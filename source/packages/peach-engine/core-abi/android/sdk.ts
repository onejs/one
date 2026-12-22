import { spawnSync } from 'node:child_process'
import { existsSync } from 'node:fs'
import { delimiter, join } from 'node:path'
import { defaultAndroidSdk } from '../../../peachsim/src/android-sdk.ts'

export const androidBunNdk = '27.1.12297006'

export function androidSdk() {
  const sdk =
    process.env.ANDROID_HOME || process.env.ANDROID_SDK_ROOT || defaultAndroidSdk()
  if (!existsSync(sdk))
    throw new Error(
      `No Android SDK at ${sdk}. Install it with Android Studio, or set ANDROID_HOME to it.`,
    )
  return sdk
}

// the packager runs java and javac from JAVA_HOME when it is set, as gradle does
export function requireJdk() {
  const home = process.env.JAVA_HOME
  if (home) process.env.PATH = join(home, 'bin') + delimiter + process.env.PATH
  if (spawnSync('javac', ['-version'], { stdio: 'ignore' }).status !== 0)
    throw new Error(
      'No JDK found. Install JDK 17 or 21, then put it on your PATH or set JAVA_HOME to it.',
    )
}
