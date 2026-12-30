import { callAndroidService, callAndroidServiceSync } from '../androidService'
import { listenToDeviceService } from '../deviceService'
import {
  LocationPermissionError,
  LocationUnavailableError,
  type OneError,
  nativeOneError,
} from '../errors'
import { assertIdentifier, assertRegion, assertRegionListener } from './validation'
import type {
  LocationPermissionStatus,
  LocationPlace,
  LocationPosition,
  LocationRegion,
  RegionCenter,
  RegionState,
} from './contracts'

export type {
  LocationPermissionStatus,
  LocationPlace,
  LocationPosition,
  LocationRegion,
  RegionCenter,
  RegionState,
}

export interface RegionSubscription {
  remove(): void
}

const call = <Result>(method: string, options?: object) =>
  callAndroidService<Result>('Location', method, options)

let nextWatch = 0

type WatchEvent = { position: LocationPosition } | { code: string; message: string }

const isWatchEvent = (event: unknown): event is WatchEvent =>
  typeof event === 'object' &&
  event !== null &&
  (('position' in event &&
    typeof event.position === 'object' &&
    event.position !== null) ||
    ('code' in event &&
      typeof event.code === 'string' &&
      'message' in event &&
      typeof event.message === 'string'))

function watchPosition(
  onPosition: (position: LocationPosition) => void,
  onError: (error: OneError) => void,
  options: { background?: boolean } = {},
): () => void {
  const id = ++nextWatch
  let active = true
  const fail = (code: string, message: string) => {
    if (active) onError(nativeOneError(code, message))
  }
  const stop = listenToDeviceService(`Location/${id}`, isWatchEvent, (event) => {
    if (!active) return
    if ('position' in event) onPosition(event.position)
    else fail(event.code, event.message)
  })
  const start = call<null>('watchPosition', {
    id,
    background: options.background === true,
  })
  void start.catch((error: unknown) => {
    stop()
    fail(
      error instanceof Error && 'code' in error && typeof error.code === 'string'
        ? error.code
        : 'E_LOCATION_UNAVAILABLE',
      error instanceof Error ? error.message : String(error),
    )
    active = false
  })
  return () => {
    if (!active) return
    active = false
    stop()
    void start.then(
      () => call('clearWatch', { id }),
      () => {},
    )
  }
}

type RegionEvent = { type: 'enter' | 'exit'; region: LocationRegion }

const isRegionEvent = (event: unknown): event is RegionEvent =>
  typeof event === 'object' &&
  event !== null &&
  'type' in event &&
  (event.type === 'enter' || event.type === 'exit') &&
  'region' in event &&
  typeof event.region === 'object' &&
  event.region !== null

function addRegionListener(
  type: RegionEvent['type'],
  listener: (region: LocationRegion) => void,
  verb: string,
): RegionSubscription {
  assertRegionListener(listener, verb)
  const remove = listenToDeviceService('Location/region', isRegionEvent, (event) => {
    if (event.type === type) listener(event.region)
  })
  return { remove }
}

export const Location = Object.freeze({
  PermissionError: LocationPermissionError,
  UnavailableError: LocationUnavailableError,
  getPermissionStatus: (): LocationPermissionStatus =>
    callAndroidServiceSync('Location', 'getPermissionStatus'),
  requestWhenInUsePermission: () =>
    call<LocationPermissionStatus>('requestWhenInUsePermission'),
  requestAlwaysAuthorization: () =>
    call<LocationPermissionStatus>('requestAlwaysAuthorization'),
  getCurrentPosition: () => call<LocationPosition>('getCurrentPosition'),
  watchPosition,
  geocodeAddress: (address: string) =>
    call<LocationPlace[]>('geocodeAddress', { address }),
  reverseGeocode: (latitude: number, longitude: number) =>
    call<LocationPlace[]>('reverseGeocode', { latitude, longitude }),
  startMonitoring(region: LocationRegion): Promise<void> {
    assertRegion(region, 'startMonitoring')
    return call('startMonitoring', { region })
  },
  stopMonitoring(identifier: string): Promise<void> {
    assertIdentifier(identifier, 'stopMonitoring')
    return call('stopMonitoring', { identifier })
  },
  monitoredRegions: (): LocationRegion[] =>
    callAndroidServiceSync('Location', 'monitoredRegions'),
  requestState(identifier: string): Promise<RegionState> {
    assertIdentifier(identifier, 'requestState')
    return call('requestState', { identifier })
  },
  addDidEnterRegionListener: (listener: (region: LocationRegion) => void) =>
    addRegionListener('enter', listener, 'addDidEnterRegionListener'),
  addDidExitRegionListener: (listener: (region: LocationRegion) => void) =>
    addRegionListener('exit', listener, 'addDidExitRegionListener'),
})
