import { observeStyleViewport, styleViewport } from '@one/runtime/native/style-viewport'
import { createNativeSchemeProvider, MetaTheme } from './nativeSchemeProvider'
import { createSchemeStore, schemeKey, type SchemeSetting } from './schemeStore'

declare global {
  function __peachDesktop(op: 'colorScheme', scheme: SchemeSetting): void
}

export function createDesktopScheme(storage: {
  getItem(key: string): string | null
  setItem(key: string, value: string): void
}) {
  const store = createSchemeStore({
    read: () => storage.getItem(schemeKey),
    write: (setting) => storage.setItem(schemeKey, setting),
    system: () => (styleViewport().dark ? 'dark' : 'light'),
    appearance: (setting) => __peachDesktop('colorScheme', setting),
    subscribeSystem: observeStyleViewport,
  })
  // every launch opens in the system's scheme, so a saved choice is put back before the first frame
  const saved = store.readPreference()
  if (saved && saved !== 'system') __peachDesktop('colorScheme', saved)
  return {
    ...store,
    SchemeProvider: createNativeSchemeProvider(store.applyProvider),
    MetaTheme,
  }
}
