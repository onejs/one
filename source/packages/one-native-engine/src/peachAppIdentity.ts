import { existsSync } from 'node:fs'
import { mkdtemp, readFile, rm } from 'node:fs/promises'
import { join } from 'node:path'
import {
  readNativeAppIdentityFromInfoPlistDictionary,
  readSigningGroups,
} from 'peachsim/native-app-identity'
import { writeIOSAppMetadata } from '../../one-v3/src/build/ios/iosAppShell'
import { parsePlistBytes } from './plist-bytes'
import type { LoadedOneProjectOptions } from '@one/bundler/project-options'

export async function readIosNativeIdentity(
  native: LoadedOneProjectOptions['native'],
  output: string,
) {
  const app = native === false ? undefined : native?.app
  if (!app?.ios?.bundleId) return null
  const directory = await mkdtemp(join(output, 'app-metadata-'))
  try {
    writeIOSAppMetadata({
      app,
      bundle: directory,
      output: directory,
      executable: app.name,
      sdk: 'iphoneos',
      deploymentTarget: app.ios.deploymentTarget ?? '17.0',
      // signed update metadata belongs to the ios app binary
      react: false,
      devURL: null,
    })
    const plist = parsePlistBytes(await readFile(join(directory, 'Info.plist')))
    const identity = readNativeAppIdentityFromInfoPlistDictionary(plist)
    if (!identity) throw new Error('One iOS app metadata has no native identity')
    const entitlementsPath = join(directory, 'App.entitlements')
    if (existsSync(entitlementsPath)) {
      const entitlements = parsePlistBytes(await readFile(entitlementsPath))
      return {
        ...identity,
        ...readSigningGroups(entitlements, (value) => value),
      }
    }
    return identity
  } finally {
    await rm(directory, { recursive: true, force: true })
  }
}
