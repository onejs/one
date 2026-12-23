import { Storage } from '../storage/index.plain.ios'
import { createDesktopScheme } from './scheme.desktop'

export type { Scheme, SchemeSetting, UserScheme } from './schemeStore'

export const {
  getSystemScheme,
  getUserScheme,
  onUserSchemeChange,
  setUserScheme,
  useSystemScheme,
  useUserScheme,
  SchemeProvider,
  MetaTheme,
} = createDesktopScheme(Storage)
