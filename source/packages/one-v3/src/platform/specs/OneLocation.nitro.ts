import type {
  LocationPermissionStatus,
  LocationPosition,
  LocationPlace,
  RegionCenter,
  RegionState,
  LocationRegion,
} from '../location/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneLocation extends HybridObject<{ ios: 'swift'; android: 'kotlin' }> {
  getPermissionStatus(): LocationPermissionStatus
  requestWhenInUsePermission(): Promise<LocationPermissionStatus>
  requestAlwaysAuthorization(): Promise<LocationPermissionStatus>
  getCurrentPosition(): Promise<LocationPosition>
  addPositionListener(
    onPosition: (position: LocationPosition) => void,
    onError: (code: string, message: string) => void,
    background: boolean,
  ): () => void
  geocodeAddress(address: string): Promise<LocationPlace[]>
  reverseGeocode(latitude: number, longitude: number): Promise<LocationPlace[]>
  startMonitoring(region: LocationRegion): Promise<void>
  stopMonitoring(identifier: string): Promise<void>
  monitoredRegions(): LocationRegion[]
  requestState(identifier: string): Promise<RegionState>
  addDidEnterRegionListener(listener: (region: LocationRegion) => void): () => void
  addDidExitRegionListener(listener: (region: LocationRegion) => void): () => void
}
