import type { ElementType } from 'react'

const registeredHosts = new Map<string, ElementType>()

export function registerNativeComponentHost(name: string, host: ElementType) {
  registeredHosts.set(name, host)
}

export function getRegisteredNativeComponentHost(name: string): ElementType | undefined {
  return registeredHosts.get(name)
}
