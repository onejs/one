import { Appearance, AppState } from 'react-native'
import { Storage } from '../storage/index'
import { createNativeSchemeProvider } from './nativeSchemeProvider'
import { createSchemeStore, schemeKey, type MetaThemeProps } from './schemeStore'

export type { Scheme, SchemeSetting, UserScheme } from './schemeStore'

const store = createSchemeStore({
  read: () => Storage.getItem(schemeKey),
  write: (setting) => Storage.setItem(schemeKey, setting),
  system: () => (Appearance.getColorScheme() === 'dark' ? 'dark' : 'light'),
  appearance: (setting) =>
    Appearance.setColorScheme(setting === 'system' ? 'unspecified' : setting),
  subscribeSystem(listener) {
    const appearance = Appearance.addChangeListener(listener)
    const state = AppState.addEventListener('change', (status) => {
      if (status === 'active') listener()
    })
    return () => {
      appearance.remove()
      state.remove()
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
