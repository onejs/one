import { observeStyleViewport, styleViewport } from '@one/runtime/native/style-viewport'
import { AppState } from '@one/runtime/one/apple-lifecycle.ios'
import { Storage } from '../storage/index.plain.ios'
import { createNativeSchemeProvider } from './nativeSchemeProvider'
import { createSchemeStore, schemeKey, type MetaThemeProps } from './schemeStore'

export type { Scheme, SchemeSetting, UserScheme } from './schemeStore'

declare global {
  function __peachCall(op: 'setAppleAppearance', style: 'light' | 'dark' | 'system'): void
}

const store = createSchemeStore({
  read: () => Storage.getItem(schemeKey),
  write: (setting) => Storage.setItem(schemeKey, setting),
  system: () => (styleViewport().dark ? 'dark' : 'light'),
  appearance: (setting) => __peachCall('setAppleAppearance', setting),
  subscribeSystem(listener) {
    const detachAppearance = observeStyleViewport(listener)
    const detachAppState = AppState.subscribe((state) => {
      if (state === 'active') listener()
    })
    return () => {
      detachAppearance()
      detachAppState()
    }
  },
})

export const {
  getSystemScheme,
  getUserScheme,
  onUserSchemeChange,
  setUserScheme,
  useSystemScheme,
  useUserScheme,
} = store

export const SchemeProvider = createNativeSchemeProvider(store.applyProvider)

export function MetaTheme(_props: MetaThemeProps) {
  return null
}
