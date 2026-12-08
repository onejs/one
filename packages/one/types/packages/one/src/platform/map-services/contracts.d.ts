export interface MapCoordinate {
    latitude: number;
    longitude: number;
}
export interface MapPlace {
    name: string;
    address: string;
    coordinate: MapCoordinate;
}
export interface MapSuggestion {
    id: string;
    title: string;
    subtitle: string;
}
export interface MapRouteStep {
    instructions: string;
    distanceMeters: number;
}
export interface MapRoute {
    distanceMeters: number;
    expectedTravelTimeSeconds: number;
    polyline: MapCoordinate[];
    steps: MapRouteStep[];
}
export type MapTransport = 'driving' | 'walking';
