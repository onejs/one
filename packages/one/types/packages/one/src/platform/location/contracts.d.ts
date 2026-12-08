export type LocationPermissionStatus = 'notDetermined' | 'restricted' | 'denied' | 'whenInUse' | 'always';
export interface LocationPosition {
    latitude: number;
    longitude: number;
    accuracy: number;
    altitude: number;
    altitudeAccuracy: number;
    course: number;
    speed: number;
    timestamp: number;
}
export interface LocationPlace {
    latitude: number;
    longitude: number;
    name?: string;
    street?: string;
    houseNumber?: string;
    city?: string;
    region?: string;
    postalCode?: string;
    country?: string;
    isoCountryCode?: string;
}
export interface RegionCenter {
    latitude: number;
    longitude: number;
}
export type RegionState = 'unknown' | 'inside' | 'outside';
export interface LocationRegion {
    identifier: string;
    center: RegionCenter;
    radius: number;
    notifyOnEntry?: boolean;
    notifyOnExit?: boolean;
    state?: RegionState;
}
