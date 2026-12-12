import type { appStoreConnectKey } from "./appStoreConnect.js";
type Key = ReturnType<typeof appStoreConnectKey>;
export type AppStoreConnectKey = Key;
type Entitlements = Record<string, unknown>;
export declare function profileCertificateFingerprints(read: (key: string) => string): string[];
export declare function localSigningIdentities(distributionOnly?: boolean): Set<string>;
export declare function decodeProfile(input: Buffer): {
    entitlements: Entitlements;
    devices: Set<string>;
    extract: (key: string, format?: string) => string;
};
export declare const profileDirectory: string;
export declare function ensureIOSAppStoreProfiles(app: string, key: Key, distribution?: 'app-store' | 'ad-hoc', signingIdentity?: string): Promise<Record<string, {
    name: string;
    path: string;
    identity: string | undefined;
}>>;
export declare function ensureMacAppStoreProfile(key: Key, bundleId: string, name: string, entitlements: Entitlements): Promise<{
    name: string;
    path: string;
    identity: string | undefined;
}>;
export {};
