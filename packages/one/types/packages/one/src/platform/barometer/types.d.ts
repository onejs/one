export interface BarometerMeasurement {
    pressure: number;
    relativeAltitude?: number;
    timestamp: number;
}
export interface BarometerSubscription {
    remove(): void;
}
