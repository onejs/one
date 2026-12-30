import { LocationPermissionError, LocationUnavailableError, type OneError } from "../errors.js";
import type { LocationPermissionStatus, LocationPosition, LocationPlace, LocationRegion, RegionCenter, RegionState } from "./contracts.js";
export type { LocationPermissionStatus, LocationPosition, LocationPlace, LocationRegion, RegionCenter, RegionState, };
export interface RegionSubscription {
    remove(): void;
}
declare function current(): Promise<LocationPosition>;
export declare const Location: Readonly<{
    PermissionError: typeof LocationPermissionError;
    UnavailableError: typeof LocationUnavailableError;
    getPermissionStatus: () => LocationPermissionStatus;
    requestWhenInUsePermission: () => Promise<LocationPermissionStatus>;
    getCurrentPosition: typeof current;
    watchPosition: (onPosition: (value: LocationPosition) => void, onError: (error: OneError) => void, options?: {
        background?: boolean;
    }) => (() => void);
    geocodeAddress: (_address: string) => Promise<LocationPlace[]>;
    reverseGeocode: (_latitude: number, _longitude: number) => Promise<LocationPlace[]>;
    requestAlwaysAuthorization: () => Promise<LocationPermissionStatus>;
    startMonitoring: (region: LocationRegion) => Promise<void>;
    stopMonitoring: (identifier: string) => Promise<void>;
    monitoredRegions: () => LocationRegion[];
    requestState: (identifier: string) => Promise<RegionState>;
    addDidEnterRegionListener: (listener: (region: LocationRegion) => void) => RegionSubscription;
    addDidExitRegionListener: (listener: (region: LocationRegion) => void) => RegionSubscription;
}>;
