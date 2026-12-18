import { installVerifiedTarball } from './verifiedDownload'

// the playwright-core the CLI provisions into its own data dir when neither
// the app nor the CLI's install tree has a playwright package. the standalone
// binary has no node_modules, so this is how it gets one. it is the exact
// package and tarball the npm install depends on: build-cli-binary.ts fails
// unless both fields match package.json and bun.lock.
export const PINNED_PLAYWRIGHT_CORE = {
  version: '1.64.1',
  integrity:
    'sha512-BC4s8y6SEVA6Q1rSxZTto8hI1KUI3xXlHGZgvGqP4IqPdI/a6FX9H29IDNz7vKo9l21b6LfYosScPL6M3xxyDQ==',
}

// registry is the npm registry origin that serves the tarball, or a passthrough
// of it; the integrity check holds either way.
export function installPinnedPlaywrightCore(destDir: string, registry: string) {
  const { version, integrity } = PINNED_PLAYWRIGHT_CORE
  const [algorithm, value] = integrity.split('-', 2)
  if (algorithm !== 'sha512' || !value) {
    throw new Error('Invalid browser installer integrity')
  }
  return installVerifiedTarball({
    url: `${registry}/playwright-core/-/playwright-core-${version}.tgz`,
    digest: { algorithm, encoding: 'base64', value },
    destDir,
    installedMarker: 'package.json',
    stripComponents: 1,
    label: 'browser installer',
  })
}
