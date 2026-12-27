// Single place to flip between the unlisted friends preview and public launch.
// See apps/onestack.dev/LAUNCH_CHECKLIST.md before switching to production.
export const SITE_CONFIG = {
  mode: 'public' as 'preview' | 'public',
  defaultOrigin: 'https://onestack.dev',
  releaseChannel: 'latest' as 'preview' | 'latest',
  cliOrigin: 'https://r2.peachsim.com/one-cli',
  npmPublished: true,
}

export function resolveSiteOrigin(requestOrUrl?: Request | string): string {
  if (typeof requestOrUrl === 'string') {
    try {
      return new URL(requestOrUrl).origin
    } catch {
      return SITE_CONFIG.defaultOrigin
    }
  }
  if (requestOrUrl) {
    try {
      return new URL(requestOrUrl.url).origin
    } catch {
      return SITE_CONFIG.defaultOrigin
    }
  }
  if (typeof window !== 'undefined' && window.location?.origin) {
    return window.location.origin
  }
  return SITE_CONFIG.defaultOrigin
}
