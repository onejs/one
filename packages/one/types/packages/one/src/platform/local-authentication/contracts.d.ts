export type LocalBiometryType = 'none' | 'touchID' | 'faceID' | 'opticID' | 'unknown';
export interface LocalAuthenticationStatus {
    available: boolean;
    biometryType: LocalBiometryType;
    errorCode?: number;
}
