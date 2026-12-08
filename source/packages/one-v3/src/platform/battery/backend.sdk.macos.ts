import { CFArrayGetCount, CFArrayGetValueAtIndex } from 'one/macos/CoreFoundation'
import { NSDictionary, ProcessInfo } from 'one/macos/Foundation'
import {
  IOPSCopyPowerSourcesInfo,
  IOPSCopyPowerSourcesList,
  IOPSGetPowerSourceDescription,
} from 'one/macos/IOKit'
import type { BatteryPowerState } from './types'

function readBattery() {
  const snapshot = IOPSCopyPowerSourcesInfo()
  if (snapshot === null) return null
  const sources = IOPSCopyPowerSourcesList(snapshot)
  if (!sources) return null
  const count = CFArrayGetCount(sources)
  for (let index = 0; index < count; index++) {
    const handle = CFArrayGetValueAtIndex(sources, index)
    if (!handle) continue
    const source = IOPSGetPowerSourceDescription(snapshot, handle)
    if (!source) continue
    const values = new NSDictionary(source.$handle)
    // the IOPSKeys.h macros are not imported into Swift.
    const present = values.object('Is Present')
    if (values.object('Type') === 'InternalBattery' && present !== false && present !== 0)
      return values
  }
  return null
}

function readPowerState(): BatteryPowerState {
  const battery = readBattery()
  const current = battery?.object('Current Capacity')
  const max = battery?.object('Max Capacity')
  const batteryLevel =
    typeof current === 'number' && typeof max === 'number' && max > 0
      ? Math.min(1, Math.max(0, current / max))
      : -1
  let batteryState: BatteryPowerState['batteryState'] = 'unknown'
  const supply = battery?.object('Power Source State')
  if (supply === 'Battery Power') batteryState = 'unplugged'
  if (supply === 'AC Power') {
    const charging = battery?.object('Is Charging')
    const charged = battery?.object('Is Charged')
    batteryState =
      charging === true || charging === 1
        ? 'charging'
        : charged === true || charged === 1 || batteryLevel === 1
          ? 'full'
          : 'notCharging'
  }
  return {
    batteryLevel,
    batteryState,
    lowPowerMode: ProcessInfo.processInfo.isLowPowerModeEnabled,
  }
}

const listeners = new Set<
  (next: BatteryPowerState, previous: BatteryPowerState) => void
>()
let timer: ReturnType<typeof setInterval> | undefined

function subscribe(
  listener: (next: BatteryPowerState, previous: BatteryPowerState) => void,
) {
  if (!timer) {
    let previous = readPowerState()
    timer = setInterval(() => {
      const next = readPowerState()
      const last = previous
      previous = next
      for (const receive of listeners) receive(next, last)
    }, 2000)
  }
  listeners.add(listener)
  return () => {
    listeners.delete(listener)
    if (!listeners.size) {
      clearInterval(timer)
      timer = undefined
    }
  }
}

const backend = {
  async getLevel() {
    return readPowerState().batteryLevel
  },
  async getState() {
    return readPowerState().batteryState
  },
  async getPowerState() {
    return readPowerState()
  },
  async isLowPowerModeEnabled() {
    return ProcessInfo.processInfo.isLowPowerModeEnabled
  },
  isAvailable() {
    return readBattery() !== null
  },
  addLevelListener(listener: (event: { batteryLevel: number }) => void) {
    return subscribe((next, previous) => {
      if (next.batteryLevel !== previous.batteryLevel)
        listener({ batteryLevel: next.batteryLevel })
    })
  },
  addStateListener(
    listener: (event: { batteryState: BatteryPowerState['batteryState'] }) => void,
  ) {
    return subscribe((next, previous) => {
      if (next.batteryState !== previous.batteryState)
        listener({ batteryState: next.batteryState })
    })
  },
  addLowPowerModeListener(listener: (event: { lowPowerMode: boolean }) => void) {
    return subscribe((next, previous) => {
      if (next.lowPowerMode !== previous.lowPowerMode)
        listener({ lowPowerMode: next.lowPowerMode })
    })
  },
}

export function batteryNative() {
  return backend
}
