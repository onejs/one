'use client'

import { useLayoutEffect, useSyncExternalStore, type ReactNode } from 'react'

export type Scheme = 'light' | 'dark'
export type SchemeSetting = 'system' | Scheme

const SCHEME_KEY = 'user-scheme'

function readStored(): SchemeSetting {
  if (typeof window === 'undefined') return 'system'
  try {
    const raw = window.localStorage.getItem(SCHEME_KEY)
    if (raw === 'light' || raw === 'dark' || raw === 'system') return raw
  } catch {
    // ignore storage access errors
  }
  return 'system'
}

function readSystem(): Scheme {
  if (typeof window === 'undefined') return 'light'
  return window.matchMedia?.('(prefers-color-scheme: dark)').matches ? 'dark' : 'light'
}

type Snapshot = { setting: SchemeSetting; value: Scheme }

let settingState: SchemeSetting = 'system'
let systemState: Scheme = 'light'
let initialized = false
let cachedSnapshot: Snapshot = { setting: 'system', value: 'light' }
const listeners = new Set<() => void>()

function emit() {
  const value = settingState === 'system' ? systemState : settingState
  if (cachedSnapshot.setting !== settingState || cachedSnapshot.value !== value) {
    cachedSnapshot = { setting: settingState, value }
  }
  for (const listener of listeners) listener()
}

function ensureInit() {
  if (initialized || typeof window === 'undefined') return
  initialized = true
  settingState = readStored()
  systemState = readSystem()
  const mq = window.matchMedia?.('(prefers-color-scheme: dark)')
  mq?.addEventListener('change', (e) => {
    systemState = e.matches ? 'dark' : 'light'
    emit()
  })
  const value = settingState === 'system' ? systemState : settingState
  cachedSnapshot = { setting: settingState, value }
}

function subscribe(listener: () => void) {
  ensureInit()
  listeners.add(listener)
  return () => {
    listeners.delete(listener)
  }
}

const serverSnapshot: Snapshot = { setting: 'system', value: 'light' }

function getSnapshot(): Snapshot {
  ensureInit()
  return cachedSnapshot
}

export function setUserScheme(next: SchemeSetting) {
  ensureInit()
  settingState = next
  if (typeof window !== 'undefined') {
    try {
      window.localStorage.setItem(SCHEME_KEY, next)
    } catch {
      // ignore storage errors
    }
  }
  emit()
}

export function useUserScheme() {
  const snap = useSyncExternalStore(subscribe, getSnapshot, () => serverSnapshot)
  return {
    setting: snap.setting,
    value: snap.value,
    set: setUserScheme,
  }
}

export function useSystemScheme(): Scheme {
  const snap = useSyncExternalStore(subscribe, getSnapshot, () => serverSnapshot)
  return snap.value
}

const BOOTSTRAP_SCRIPT = `(()=>{let e=null;try{e=localStorage.getItem(${JSON.stringify(SCHEME_KEY)})}catch{}const t=e==='dark'||e==='light'?e:(window.matchMedia('(prefers-color-scheme: dark)').matches?'dark':'light');const c=document.documentElement.classList;c.remove('t_light','t_dark');c.add(t==='dark'?'t_dark':'t_light')})()`

export function SchemeProvider({ children }: { children?: ReactNode }) {
  const { value } = useUserScheme()

  useLayoutEffect(() => {
    const classes = document.documentElement.classList
    classes.remove(value === 'dark' ? 't_light' : 't_dark')
    classes.add(value === 'dark' ? 't_dark' : 't_light')
  }, [value])

  return (
    <>
      <script
        suppressHydrationWarning
        dangerouslySetInnerHTML={{ __html: BOOTSTRAP_SCRIPT }}
      />
      {children}
    </>
  )
}

const HERO_COLORS = { light: '#eeece6', dark: '#0a0a0a' } satisfies Record<Scheme, string>
const SCHEME_COLORS = { light: '#ffffff', dark: '#141414' } satisfies Record<Scheme, string>

// one theme-color per system scheme so the server html is right before any
// script runs; a stored scheme override applies once the scheme store loads
export function MetaTheme({ heroTop }: { heroTop: boolean }) {
  const { setting, value } = useUserScheme()
  const colorFor = (scheme: Scheme) =>
    (heroTop ? HERO_COLORS : SCHEME_COLORS)[setting === 'system' ? scheme : value]
  return (
    <>
      <meta
        suppressHydrationWarning
        name="theme-color"
        media="(prefers-color-scheme: light)"
        content={colorFor('light')}
      />
      <meta
        suppressHydrationWarning
        name="theme-color"
        media="(prefers-color-scheme: dark)"
        content={colorFor('dark')}
      />
    </>
  )
}
