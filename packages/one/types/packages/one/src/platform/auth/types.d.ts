export type { AppleAuthScope, AppleCredentialState, AppleRealUserStatus, } from "./contracts.js";
import type { AppleAuthScope, AppleCredentialState, AppleRealUserStatus } from "./contracts.js";
export interface AppleFullName {
    namePrefix: string | null;
    givenName: string | null;
    middleName: string | null;
    familyName: string | null;
    nameSuffix: string | null;
    nickname: string | null;
}
export interface AppleCredential {
    user: string;
    state: string | null;
    fullName: AppleFullName | null;
    email: string | null;
    realUserStatus: AppleRealUserStatus;
    identityToken: string | null;
    authorizationCode: string | null;
}
export type AppleSignInResult = {
    type: 'success';
    credential: AppleCredential;
} | {
    type: 'cancel';
};
export interface AppleSignInOptions {
    requestedScopes?: AppleAuthScope[];
    state?: string;
    nonce?: string;
}
export interface AppleAuth {
    readonly isAvailable: boolean;
    signIn(options?: AppleSignInOptions): Promise<AppleSignInResult>;
    getCredentialState(user: string): Promise<AppleCredentialState>;
}
