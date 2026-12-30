import { nativeDriver, validateNativeOpen } from './transport'
import type { TestSuite } from '../../../one-v3/src/testing/runTests'
import type { OpenOptions } from '../../../one-v3/src/testing/types'
import type { NativeApp, NativeOptions, NativeTarget } from './transport'

export async function prepareNative(
  target: NativeTarget,
  config: NativeOptions,
): Promise<TestSuite> {
  if ((target === 'ios' || target === 'macos') && process.platform !== 'darwin')
    throw new Error(`The ${target} target requires macOS`)
  if (config.scheme && !/^[a-z][a-z\d+.-]*$/i.test(config.scheme))
    throw new Error('--scheme must name a URL scheme')
  let launch: (options: OpenOptions) => Promise<NativeApp>
  let cleanup = async () => {}
  if (target === 'ios') {
    const app = await (await import('./ios')).iosTarget(config)
    launch = app.open
    cleanup = app.close
  } else if (target === 'android')
    launch = await (await import('./android')).androidTarget(config)
  else if (target === 'linux') launch = (await import('./linux')).linuxTarget(config)
  else if (target === 'windows')
    launch = (await import('./windows')).windowsTarget(config)
  else {
    const app = await (await import('./macos')).macosTarget(config)
    launch = app.open
    cleanup = app.close
  }
  let active = false
  return {
    async open(options) {
      if (active) throw new Error('Only one native app can be open at a time')
      validateNativeOpen(options, target)
      active = true
      try {
        const app = await launch(options)
        return nativeDriver({
          ...app,
          async close() {
            try {
              await app.close()
            } finally {
              active = false
            }
          },
        })
      } catch (error) {
        active = false
        throw error
      }
    },
    close: cleanup,
  }
}
