import { isSafeNavigationUrl } from '../router/navigationLocation'

// the purity annotation covers the property reads and nested construction too.
export const Linking = /* @__PURE__ */ (() =>
  Object.freeze({
    async initialURL() {
      return typeof window === 'undefined' ? null : window.location.href
    },
    open(url: string) {
      if (typeof url !== 'string' || !isSafeNavigationUrl(url)) {
        return Promise.reject(new Error('Linking.open: unsupported URL scheme'))
      }
      window.open(url, '_blank', 'noopener')
      return Promise.resolve()
    },
    subscribe(listener: (url: string) => void) {
      if (typeof window === 'undefined') return () => {}
      const onPopState = () => listener(window.location.href)
      window.addEventListener('popstate', onPopState)
      return () => window.removeEventListener('popstate', onPopState)
    },
  }))()
