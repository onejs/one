import {
  useCallback,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  useSyncExternalStore,
} from 'react'

type Box<T> = { value: T }

type PartStore<T> = {
  entries: Box<T>[]
  mounted: boolean
  revision: number
  listeners: Set<() => void>
  reorder: () => void
}

// ordered context registry for native compound controls whose parts render
// through wrapper components and must report their data in React tree order
export type PartRegistry<T> = {
  store: PartStore<T>
  generation: number
}

export const outOfView = { display: 'none' } as const

function notify<T>(store: PartStore<T>) {
  store.revision++
  for (const listener of store.listeners) listener()
}

function markMounted<T>(store: PartStore<T>) {
  store.mounted = true
}

function registerBox<T>(store: PartStore<T>, box: Box<T>, late: boolean) {
  store.entries.push(box)
  if (late) store.reorder()
  notify(store)
  return () => {
    const index = store.entries.indexOf(box)
    if (index >= 0) store.entries.splice(index, 1)
    notify(store)
  }
}

function updateBox<T>(
  store: PartStore<T>,
  box: Box<T>,
  value: T,
  equal: (a: T, b: T) => boolean,
) {
  if (equal(box.value, value)) return
  box.value = value
  notify(store)
}

export function usePartRegistry<T>(): PartRegistry<T> {
  const [generation, setGeneration] = useState(0)
  const [store] = useState<PartStore<T>>(() => ({
    entries: [],
    mounted: false,
    revision: 0,
    listeners: new Set(),
    reorder: () => setGeneration((current) => current + 1),
  }))
  useLayoutEffect(() => markMounted(store), [store])
  return useMemo(() => ({ store, generation }), [store, generation])
}

export function useRegistryValues<T>(registry: PartRegistry<T>): readonly T[] {
  const { store } = registry
  const subscribe = useCallback(
    (listener: () => void) => {
      store.listeners.add(listener)
      return () => store.listeners.delete(listener)
    },
    [store],
  )
  const read = useCallback(() => store.revision, [store])
  const revision = useSyncExternalStore(subscribe, read, read)
  return useMemo(() => {
    void revision
    return store.entries.map((entry) => entry.value)
  }, [store, revision])
}

export function useRegisteredPart<T>(
  registry: PartRegistry<T> | null,
  value: T,
  equal: (a: T, b: T) => boolean,
) {
  const [box] = useState<Box<T>>(() => ({ value }))
  const registered = useRef(false)
  const store = registry?.store ?? null
  const generation = registry?.generation ?? 0
  useLayoutEffect(() => {
    if (!store) return
    const late = !registered.current && store.mounted
    registered.current = true
    return registerBox(store, box, late)
  }, [store, box, generation])
  useLayoutEffect(() => {
    if (!store) return
    updateBox(store, box, value, equal)
  })
}
