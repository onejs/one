import type { NativeSyncFactory, NativeSyncHost } from './syncNative'

// in-memory sync host for runtimes without the OneNative TurboModule (web,
// node). this is the platform implementation there, the way Expo's web
// useNativeState is useState-backed: there is no native entry to fall back
// from. native platforms never resolve this module.
type Listener<T> = (value: T) => void

type MemoryState<T> = {
  value: T
  onChange: Listener<T> | null
}

export function createMemorySyncFactory(): NativeSyncFactory {
  let nextId = 1
  return {
    create<T>(initial: T): NativeSyncHost<T> {
      const id = nextId++
      const state: MemoryState<T> = { value: initial, onChange: null }
      let released = false
      const assertActive = () => {
        if (released) throw new Error('OneNativeSyncState was released')
      }
      return {
        id,
        get: () => {
          assertActive()
          return state.value
        },
        set: (next: T) => {
          assertActive()
          state.value = next
          state.onChange?.(next)
        },
        setOnChange: (listener: Listener<T> | null) => {
          state.onChange = listener ?? null
        },
        release: () => {
          released = true
        },
      }
    },
  }
}
