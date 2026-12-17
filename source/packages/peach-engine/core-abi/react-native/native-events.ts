import { forwardDeviceEvents } from '@one/runtime/native/device-events'
import DeviceEventEmitter from 'react-native/Libraries/EventEmitter/RCTDeviceEventEmitter'

export { DeviceEventEmitter }

forwardDeviceEvents((name, ...args) => DeviceEventEmitter.emit(name, ...args))
