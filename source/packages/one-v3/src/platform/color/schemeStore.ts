import { createContext, useContext, useSyncExternalStore } from 'react'
import type { ReactNode } from 'react'

export type Scheme = 'light' | 'dark'
export type SchemeSetting = Scheme | 'system'

export type UserScheme = {
  setting: SchemeSetting
  value: Scheme
  set(setting: SchemeSetting): void
}

type SchemeListener = (setting: SchemeSetting, value: Scheme) => void
export type SchemeProviderProps = {
  children?: ReactNode
  getClassName?(name: Scheme): string
  defaultScheme?: Scheme
  forceScheme?: Scheme
}

export type MetaThemeProps = {
  color?: string
  darkColor: string
  lightColor: string
}

export const schemeKey = 'vxrn-scheme'
export const SchemeContext = createContext<Scheme | undefined>(undefined)

interface Adapter {
  read(): string | null
  write(setting: SchemeSetting): void
  system(): Scheme
  subscribeSystem(listener: () => void): () => void
  appearance?(setting: SchemeSetting): void
  serverSnapshot?: boolean
}

export function createSchemeStore(adapter: Adapter) {
  let preference: SchemeSetting | undefined
  let forced: Scheme | undefined
  let unsubscribeSystem: (() => void) | undefined
  let current: Pick<UserScheme, 'setting' | 'value'> = {
    setting: 'system',
    value: 'light',
  }
  const listeners = new Set<() => void>()
  const server = current

  function readPreference(): SchemeSetting | undefined {
    if (preference) return preference
    const stored = adapter.read()
    if (stored === 'light' || stored === 'dark' || stored === 'system')
      preference = stored
    return preference
  }

  function getUserScheme() {
    const setting = forced ?? readPreference() ?? 'system'
    const value = setting === 'system' ? adapter.system() : setting
    if (current.setting !== setting || current.value !== value)
      current = { setting, value }
    return current
  }

  function notify() {
    const next = current
    if (next !== getUserScheme()) {
      for (const listener of listeners) listener()
    }
  }

  function subscribe(listener: () => void) {
    listeners.add(listener)
    unsubscribeSystem ??= adapter.subscribeSystem(notify)
    return () => {
      listeners.delete(listener)
      if (listeners.size === 0) {
        unsubscribeSystem?.()
        unsubscribeSystem = undefined
      }
    }
  }

  function setUserScheme(setting: SchemeSetting) {
    if (forced) return
    preference = setting
    adapter.write(setting)
    adapter.appearance?.(setting)
    notify()
  }

  function applyProvider(force: Scheme | undefined, fallback: Scheme | undefined) {
    const previous = forced
    if (forced !== force) {
      forced = force
      adapter.appearance?.(force ?? readPreference() ?? 'system')
      notify()
    }
    if (fallback && !force && !readPreference()) setUserScheme(fallback)
    return () => {
      if (forced !== force || forced === previous) return
      forced = previous
      adapter.appearance?.(previous ?? readPreference() ?? 'system')
      notify()
    }
  }

  function onUserSchemeChange(listener: SchemeListener) {
    const deliver = () => {
      const { setting, value } = getUserScheme()
      listener(setting, value)
    }
    const dispose = subscribe(deliver)
    deliver()
    return dispose
  }

  function useUserScheme(): UserScheme {
    const override = useContext(SchemeContext)
    const snapshot = useSyncExternalStore(
      subscribe,
      getUserScheme,
      adapter.serverSnapshot ? () => server : getUserScheme,
    )
    return override
      ? { setting: override, value: override, set: setUserScheme }
      : { ...snapshot, set: setUserScheme }
  }

  function useSystemScheme(): Scheme {
    return useSyncExternalStore(
      adapter.subscribeSystem,
      adapter.system,
      adapter.serverSnapshot ? () => 'light' : adapter.system,
    )
  }

  return {
    applyProvider,
    getSystemScheme: adapter.system,
    getUserScheme,
    onUserSchemeChange,
    readPreference,
    setUserScheme,
    useSystemScheme,
    useUserScheme,
  }
}
