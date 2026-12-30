import {
  LocationPermissionError,
  LocationUnavailableError,
  type OneError,
} from '../errors'
import { missingNativeBuild } from '../nativeError'
import { assertIdentifier, assertRegion, assertRegionListener } from './validation'
import type {
  LocationPermissionStatus,
  LocationPosition,
  LocationPlace,
  LocationRegion,
  RegionCenter,
  RegionState,
} from './contracts'

export type {
  LocationPermissionStatus,
  LocationPosition,
  LocationPlace,
  LocationRegion,
  RegionCenter,
  RegionState,
}
export interface RegionSubscription {
  remove(): void
}

export const Location = Object.freeze({
  PermissionError: LocationPermissionError,
  UnavailableError: LocationUnavailableError,
  getPermissionStatus: (): LocationPermissionStatus => 'denied',
  requestWhenInUsePermission: (): Promise<LocationPermissionStatus> =>
    Promise.resolve('denied'),
  requestAlwaysAuthorization: (): Promise<LocationPermissionStatus> =>
    Promise.resolve('denied'),
  getCurrentPosition: (): Promise<LocationPosition> =>
    Promise.reject(missingNativeBuild('Location.getCurrentPosition')),
  watchPosition:
    (
      _onPosition: (position: LocationPosition) => void,
      _onError: (error: OneError) => void,
      _options: { background?: boolean } = {},
    ): (() => void) =>
    () => {},
  geocodeAddress: (_address: string): Promise<LocationPlace[]> => Promise.resolve([]),
  reverseGeocode: (_latitude: number, _longitude: number): Promise<LocationPlace[]> =>
    Promise.resolve([]),
  startMonitoring: (region: LocationRegion): Promise<void> => {
    assertRegion(region, 'startMonitoring')
    return Promise.resolve()
  },
  stopMonitoring: (identifier: string): Promise<void> => {
    assertIdentifier(identifier, 'stopMonitoring')
    return Promise.resolve()
  },
  monitoredRegions: (): LocationRegion[] => [],
  requestState: (identifier: string): Promise<RegionState> => {
    assertIdentifier(identifier, 'requestState')
    return Promise.resolve('unknown')
  },
  addDidEnterRegionListener: (
    listener: (region: LocationRegion) => void,
  ): RegionSubscription => {
    assertRegionListener(listener, 'addDidEnterRegionListener')
    return { remove: () => {} }
  },
  addDidExitRegionListener: (
    listener: (region: LocationRegion) => void,
  ): RegionSubscription => {
    assertRegionListener(listener, 'addDidExitRegionListener')
    return { remove: () => {} }
  },
})
