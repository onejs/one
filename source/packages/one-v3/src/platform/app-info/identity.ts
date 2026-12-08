import type { AppIdentity, AppMeta } from './types'

interface AppConfig {
  name?: string
  scheme?: string
  url?: string
  version?: string
  meta?: AppMeta
}

export function readAppConfiguration(source: string | undefined) {
  const config: AppConfig = source ? JSON.parse(source) : {}
  const identity: AppIdentity = {
    name: config.name ?? null,
    scheme: config.scheme ?? null,
    url: config.url ?? null,
    meta: Object.freeze(config.meta ?? {}),
  }
  return { identity, version: config.version ?? null }
}

export const { identity: appIdentity, version: appVersion } = readAppConfiguration(
  process.env.ONE_APP,
)
