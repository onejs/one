import { One } from 'one'
import { Audio, type World } from 'one/game'
import { useSyncExternalStore } from 'react'

type Settings = { sound: boolean; haptics: boolean; graphics: 'high' | 'medium' | 'low' }

const key = 'settings'
const defaults: Settings = { sound: true, haptics: true, graphics: 'high' }
const listeners = new Set<() => void>()
let current: Settings | undefined

function read(): Settings {
  const saved: Partial<Settings> = JSON.parse(One.Storage.getItem(key) ?? '{}')
  return { ...defaults, ...saved }
}

export function settings() {
  return (current ??= read())
}

export function changeSettings(next: Partial<Settings>) {
  current = { ...settings(), ...next }
  One.Storage.setItem(key, JSON.stringify(current))
  for (const listener of listeners) listener()
}

export function useSettings() {
  return useSyncExternalStore(
    (listener) => {
      listeners.add(listener)
      return () => void listeners.delete(listener)
    },
    settings,
    () => defaults,
  )
}

export function applySound(world: World) {
  world.set(Audio.Bus, { ...world.get(Audio.Bus), master: settings().sound ? 1 : 0 })
}

export const haptics = {
  selection: () => {
    if (settings().haptics) One.Haptics.selection()
  },
  impact: (...args: Parameters<typeof One.Haptics.impact>) => {
    if (settings().haptics) One.Haptics.impact(...args)
  },
  notification: (...args: Parameters<typeof One.Haptics.notification>) => {
    if (settings().haptics) One.Haptics.notification(...args)
  },
}
