import { androidListener, callAndroidService } from '../androidService'
import type { BatteryPowerState } from './types'

const listen = androidListener(
  'Battery',
  (event): event is BatteryPowerState =>
    typeof event === 'object' &&
    event !== null &&
    'batteryLevel' in event &&
    typeof event.batteryLevel === 'number' &&
    'batteryState' in event &&
    typeof event.batteryState === 'string' &&
    'lowPowerMode' in event &&
    typeof event.lowPowerMode === 'boolean',
)

function changes<Key extends keyof BatteryPowerState>(key: Key) {
  return (listener: (event: Pick<BatteryPowerState, Key>) => void) => {
    let previous: BatteryPowerState[Key] | undefined
    return listen((state) => {
      if (previous !== state[key]) listener(state)
      previous = state[key]
    })
  }
}

const getPowerState = () =>
  callAndroidService<BatteryPowerState>('Battery', 'getPowerState')
const backend = {
  getPowerState,
  getLevel: async () => (await getPowerState()).batteryLevel,
  getState: async () => (await getPowerState()).batteryState,
  isLowPowerModeEnabled: async () => (await getPowerState()).lowPowerMode,
  isAvailable: () => true,
  addLevelListener: changes('batteryLevel'),
  addStateListener: changes('batteryState'),
  addLowPowerModeListener: changes('lowPowerMode'),
}

export function batteryNative() {
  return backend
}
