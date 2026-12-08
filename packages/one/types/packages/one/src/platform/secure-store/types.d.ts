export type SecureStoreAccessibility = 'afterFirstUnlock' | 'afterFirstUnlockThisDeviceOnly' | 'always' | 'alwaysThisDeviceOnly' | 'whenPasscodeSetThisDeviceOnly' | 'whenUnlocked' | 'whenUnlockedThisDeviceOnly';
export interface SecureStoreOptions {
    keychainService?: string;
    keychainAccessible?: SecureStoreAccessibility;
    requireAuthentication?: boolean;
    authenticationPrompt?: string;
    accessGroup?: string;
}
