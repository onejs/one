import { readFileSync } from 'node:fs'
import { resolve } from 'node:path'
import { assembleInstalledAppleApp } from './assemble'
import { appleSDK } from './link'
import { readAppleRuntime } from './runtime'
import type { AppleDevTarget } from '../../../one-native-engine/src/devTarget'

export {
  openAppleDevHost,
  deviceServerHost,
} from '../../../one-native-engine/src/devTarget'
export { createCoreDevRoutes } from '../ios/dev-server'
export { installedAndroidDevHost, openAndroidDevHost } from '../android/dev'
export { openWindowsDevHost } from '../windows/cli'

export function installedAppleDevHost(
  root: string,
  target: AppleDevTarget,
  runtimeDirectory: string,
) {
  const toolDirectory = resolve(import.meta.dirname, '../../../..')
  const abi = readFileSync(resolve(toolDirectory, 'core-abi-version'), 'utf8').trim()
  const sdk = appleSDK(target)
  const runtime = readAppleRuntime(runtimeDirectory, sdk, abi)
  return {
    macFacades: runtime.sdkFacades,
    build: (output: string, devURL: URL) =>
      assembleInstalledAppleApp({ root, output, toolDirectory, runtime, sdk, devURL }),
  }
}
