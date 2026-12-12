import { readFileSync } from 'node:fs'
import { resolve } from 'node:path'
import { assembleInstalledAppleApp } from './assemble'
import { readAppleRuntime } from './runtime'

export {
  openAppleDevHost,
  deviceServerHost,
} from '../../../one-native-engine/src/devTarget'
export { createCoreDevRoutes } from '../ios/dev-server'
export { installedAndroidDevHost, openAndroidDevHost } from '../android/dev'

export function installedAppleDevHost(
  root: string,
  target: 'ios' | 'ios-simulator' | 'macos',
  runtimeDirectory: string,
) {
  const toolDirectory = resolve(import.meta.dirname, '../../../..')
  const abi = readFileSync(resolve(toolDirectory, 'core-abi-version'), 'utf8').trim()
  const sdk =
    target === 'ios' ? 'iphoneos' : target === 'macos' ? 'macosx' : 'iphonesimulator'
  const runtime = readAppleRuntime(runtimeDirectory, sdk, abi)
  return {
    macFacades: runtime.sdkFacades,
    build: (output: string, devURL: URL) =>
      assembleInstalledAppleApp({ root, output, toolDirectory, runtime, sdk, devURL }),
  }
}
