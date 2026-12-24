import fs from 'node:fs'
import { homedir } from 'node:os'
import path from 'node:path'

export function defaultAndroidSdk() {
  return path.join(
    process.env.HOME || homedir(),
    process.platform === 'darwin' ? 'Library/Android/sdk' : 'Android/Sdk',
  )
}

// the SDK gradle builds with: the environment's, else the default install
export function androidSdkRoot(env: NodeJS.ProcessEnv): string | undefined {
  const configured = env.ANDROID_HOME || env.ANDROID_SDK_ROOT
  if (configured) return configured
  const sdk = defaultAndroidSdk()
  return fs.existsSync(path.join(sdk, 'platforms')) ? sdk : undefined
}

// gradle and kotlinc find the JVM through JAVA_HOME or PATH
export function javaCommand(env: NodeJS.ProcessEnv): string {
  return env.JAVA_HOME ? path.join(env.JAVA_HOME, 'bin', 'java') : 'java'
}
