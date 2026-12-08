import { useLayoutEffect, useState, useSyncExternalStore } from 'react'

// Base UI's handle and its store, for one popup shared by many triggers. it holds
// no platform elements, so the web and iOS halves share it

export type PopupSnapshot<Payload> = {
  open: boolean
  disabled: boolean
  activeId: string | undefined
  payload: Payload | undefined
  popupId: string | undefined
  anchorName: string | undefined
}

export type PopupRootEvents = { open: (triggerId: string) => void; close: () => void }

type TriggerEntry<Payload> = { element: HTMLElement | null; payload: Payload | undefined }

export class PopupStore<Payload, Events extends PopupRootEvents> {
  snapshot: PopupSnapshot<Payload> = {
    open: false,
    disabled: false,
    activeId: undefined,
    payload: undefined,
    popupId: undefined,
    anchorName: undefined,
  }
  triggers = new Map<string, TriggerEntry<Payload>>()
  root: Events | null = null
  listeners = new Set<() => void>()

  subscribe = (listener: () => void) => {
    this.listeners.add(listener)
    return () => {
      this.listeners.delete(listener)
    }
  }
  get = () => this.snapshot
  set(patch: Partial<PopupSnapshot<Payload>>) {
    const next = { ...this.snapshot, ...patch }
    if (
      Object.keys(patch).every((key) =>
        Object.is(Reflect.get(next, key), Reflect.get(this.snapshot, key)),
      )
    )
      return
    this.snapshot = next
    for (const listener of this.listeners) listener()
  }
  // the first trigger is active until another opens the popup, so a single
  // trigger is always the one it belongs to
  register(id: string) {
    this.triggers.set(id, { element: null, payload: undefined })
    if (this.snapshot.activeId === undefined)
      this.set({ activeId: id, payload: undefined })
    return () => {
      this.triggers.delete(id)
      if (this.snapshot.activeId !== id) return
      const [next] = this.triggers
      this.set({ activeId: next?.[0], payload: next?.[1].payload })
    }
  }
  setElement(id: string, element: HTMLElement | null) {
    const entry = this.triggers.get(id)
    if (entry) entry.element = element
  }
  setPayload(id: string, payload: Payload | undefined) {
    const entry = this.triggers.get(id)
    if (!entry) return
    entry.payload = payload
    if (this.snapshot.activeId === id) this.set({ payload })
  }
  emit() {
    this.snapshot = { ...this.snapshot }
    for (const listener of this.listeners) listener()
  }
  attach(root: Events) {
    this.root = root
    return () => {
      if (this.root === root) this.root = null
    }
  }
}

// each part subclasses the handle, so a Tooltip's handle is not a Popover's
export class PopupHandle<Payload, Events extends PopupRootEvents> {
  #store = new PopupStore<Payload, Events>()
  static storeOf<Payload, Events extends PopupRootEvents>(
    handle: PopupHandle<Payload, Events>,
  ) {
    return handle.#store
  }
  open(triggerId: string) {
    this.#store.root?.open(triggerId)
  }
  close() {
    this.#store.root?.close()
  }
  get isOpen() {
    return this.#store.snapshot.open
  }
}

export const storeOf = PopupHandle.storeOf

export function useSharedTrigger<Payload, Events extends PopupRootEvents>(
  store: PopupStore<Payload, Events>,
  id: string,
  payload: Payload | undefined,
) {
  const snapshot = useSyncExternalStore(store.subscribe, store.get, store.get)
  const [element, setElement] = useState<HTMLElement | null>(null)
  useLayoutEffect(() => store.register(id), [store, id])
  useLayoutEffect(() => store.setElement(id, element), [store, id, element])
  useLayoutEffect(() => store.setPayload(id, payload), [store, id, payload])
  const active = snapshot.activeId === id
  return { snapshot, active, open: snapshot.open && active, setElement }
}
