import { observeStyleViewport, styleViewport } from '@one/runtime/native/style-viewport'
import { callAndroidServiceSync } from '../androidService'
import { Storage } from '../storage/plain.android'
import { createNativeSchemeProvider } from './nativeSchemeProvider'
import { createSchemeStore, schemeKey } from './schemeStore'

export { MetaTheme } from './nativeSchemeProvider'
export type { Scheme, SchemeSetting, UserScheme } from './schemeStore'

const store = createSchemeStore({
  read: () => Storage.getItem(schemeKey),
  write: (setting) => Storage.setItem(schemeKey, setting),
  system: () => (styleViewport().dark ? 'dark' : 'light'),
  appearance: (setting) => callAndroidServiceSync('Appearance', setting),
  subscribeSystem: observeStyleViewport,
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
