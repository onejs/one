import { appIdentity, appVersion, readAppConfiguration } from './identity'
import type { ReloadableAppInfo as AppInfoApi } from './types'

export type { AppInfoApi }

function createWebAppInfo({
  identity,
  version,
}: ReturnType<typeof readAppConfiguration>): AppInfoApi {
  return Object.freeze({
    ...identity,
    version,
    build: null,
    applicationId: null,
    bundleURL: null,
    reload() {
      if (typeof window !== 'undefined') window.location?.reload()
    },
  })
}

export function webAppInfoFromEnvironment(source: string | undefined): AppInfoApi {
  return createWebAppInfo(readAppConfiguration(source))
}

export const AppInfo = createWebAppInfo({ identity: appIdentity, version: appVersion })
