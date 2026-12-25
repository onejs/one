import { fileURLToPath } from 'node:url'
import { join, modulePath } from '@one/bundler/host-paths'

export const sdkFacades = modulePath(
  fileURLToPath(new URL('./dist/esm/ios/', import.meta.url)),
)

export const macSdkFacadeId = /^apple-sdk\/macos\/(\w+)\.ts$/

export function macSdkFacadeModule(specifier: string) {
  return /^one\/macos\/([A-Z_]\w*)$/.exec(specifier)?.[1]
}

export function resolveSdkFacade(specifier: string) {
  const source = /^one\/ios\/(\w+(?:\/\w+)?)$/.exec(specifier)
  if (source) return join(sdkFacades, source[1] + '.mjs')
}
