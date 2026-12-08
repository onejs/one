import { useLayoutEffect, useRef, useState, useSyncExternalStore } from 'react'
import { Box, type BoxProps, type PeachInstance } from './react-client'

const hosts = new Map<string, PeachInstance>()
const listeners = new Set<() => void>()
const portalNames = new Map<symbol, string | undefined>()
const lastPortalByName = new Map<string, symbol>()
const changed = () => {
  for (const listener of listeners) listener()
}
const subscribe = (listener: () => void) => {
  listeners.add(listener)
  return () => {
    listeners.delete(listener)
  }
}

export function usePortalHostRef(name: string) {
  const instance = useRef<PeachInstance>(null)
  useLayoutEffect(() => {
    const host = instance.current!
    hosts.set(name, host)
    changed()
    return () => {
      if (hosts.get(name) === host) {
        hosts.delete(name)
        changed()
      }
    }
  }, [name])
  return instance
}

export function PortalHost({ name, ...props }: BoxProps & { name: string }) {
  return <Box {...props} ref={usePortalHostRef(name)} />
}

function portalNamesChanged() {
  lastPortalByName.clear()
  for (const [key, name] of portalNames) {
    if (name) lastPortalByName.set(name, key)
  }
  changed()
}

export function usePortalReplaced(name?: string) {
  const [key] = useState(() => Symbol())
  useLayoutEffect(
    () => () => {
      const activeName = portalNames.get(key)
      portalNames.delete(key)
      if (activeName) portalNamesChanged()
    },
    [key],
  )
  useLayoutEffect(() => {
    const previous = portalNames.get(key)
    portalNames.set(key, name)
    if (previous !== name && (previous || name)) portalNamesChanged()
  }, [key, name])
  const snapshot = () => {
    const last = name ? lastPortalByName.get(name) : undefined
    return last !== undefined && last !== key
  }
  return useSyncExternalStore(subscribe, snapshot, snapshot)
}

export function usePortalHost(hostName?: string) {
  const snapshot = () => (hostName ? hosts.get(hostName) : undefined)
  return useSyncExternalStore(subscribe, snapshot, snapshot)
}
