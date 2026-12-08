import { useCallback, useState, useSyncExternalStore } from 'react'
import { createSyncState, isSyncState, type SyncState } from './syncStore'

// observable state shared between JavaScript and native views, matching Expo's
// useNativeState surface: one handle feeds any number of controlled props, so
// every bound view converges on the same value. the handle is created once per
// hook instance; writes go straight to the sync store and notify subscribers
// in the same frame, never waiting for a React render. the component itself
// subscribes so `.value` reads in render stay live.
export type NativeState<T> = SyncState<T>

export function useNativeState<T>(initial: T): NativeState<T> {
  const [state] = useState(() => createSyncState(initial))
  useSyncExternalStore(state.subscribe, state.getSnapshot, state.getSnapshot)
  return state
}

// the handle behind a sync value prop, or null for a plain scalar. generated
// adapters use this to bind native views to the caller's entry.
export function syncHandleOf<T>(
  value: T | SyncState<T> | undefined,
): SyncState<T> | null {
  return isSyncState<T>(value) ? value : null
}

// resolves a sync value prop to the plain scalar the native view carries. a
// handle subscribes, so writes from any bound view re-render this one; a plain
// scalar passes through untouched.
export function useSyncValue<T>(value: T | SyncState<T>): T
export function useSyncValue<T>(value: T | SyncState<T> | undefined): T | undefined
export function useSyncValue<T>(value: T | SyncState<T> | undefined): T | undefined {
  const handle = syncHandleOf<T>(value)
  const subscribe = useCallback(
    (notify: () => void) => (handle ? handle.subscribe(notify) : () => {}),
    [handle],
  )
  const getSnapshot = useCallback(
    () => (isSyncState<T>(value) ? value.getSnapshot() : value),
    [value],
  )
  return useSyncExternalStore(subscribe, getSnapshot, getSnapshot)
}
