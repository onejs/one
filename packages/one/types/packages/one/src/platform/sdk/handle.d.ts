import type { NativeObject } from "../contracts/nativeObject.js";
export interface SDKHandleFields {
    readonly typeName: string;
    readonly identity?: string;
    readonly superclasses?: string[];
    readonly callable?: boolean;
}
export interface OneSDKHandle extends SDKHandleFields, NativeObject {
}
export interface SDKHandle {
    readonly $observable: {};
}
export declare class SDKHandle {
    readonly $handle: OneSDKHandle;
    readonly $identity: string | OneSDKHandle;
    constructor($handle: OneSDKHandle, $identity?: string | OneSDKHandle);
}
export type SDKSequence<T> = SDKHandle & {
    readonly $element: T;
};
