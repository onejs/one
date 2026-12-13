import { androidListener, callAndroidService } from '../androidService'
import type { NetworkState } from './types'

const backend = {
  getState: () => callAndroidService<NetworkState>('Network', 'getState'),
  addStateListener: androidListener(
    'Network',
    (event): event is NetworkState =>
      typeof event === 'object' &&
      event !== null &&
      'type' in event &&
      typeof event.type === 'string' &&
      'isConnected' in event &&
      typeof event.isConnected === 'boolean' &&
      'isInternetReachable' in event &&
      typeof event.isInternetReachable === 'boolean',
  ),
}

export function networkNative() {
  return backend
}
