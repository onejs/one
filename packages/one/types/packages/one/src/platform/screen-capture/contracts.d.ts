export type ScreenCaptureState = 'active' | 'inactive' | 'unspecified';
export interface ScreenCaptureResult {
    uri: string;
    width: number;
    height: number;
    size: number;
}
