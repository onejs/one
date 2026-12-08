import { SDKHandle, type OneSDKHandle } from "./handle.js";
import type { WireHint } from "./types.js";
import type { OneSDKValue, SDKNative } from "./wireContract.js";
export { SDKHandle } from "./handle.js";
export type { OneSDKHandle, SDKSequence } from "./handle.js";
export type { OneSDKPoint, OneSDKRect, OneSDKResult, OneSDKValue, SDKNative, } from "./wireContract.js";
export type { WireHint } from "./types.js";
export type Implements<P> = Partial<P>;
export type NativeOut<T> = {
    value: T;
};
export type NativeError = SDKHandle & {
    readonly message?: string;
};
export type NativeMap<K, V> = Map<K, V>;
export type Handle<_Name = string, _Args = unknown> = SDKHandle;
type Wrapper = new (handle: OneSDKHandle, identity?: string) => SDKHandle;
type Method = {
    id: number;
    args?: (number | null)[];
    hints?: (WireHint | null)[];
};
type PropertyTable = {
    module: string;
    properties: Record<string, number>;
};
type ClassTable = PropertyTable & {
    methods?: Record<string, Method>;
};
export declare function setSDKNative(native: SDKNative | (() => SDKNative)): void;
export declare function registerSDKClass(swiftName: string, wrapper: Wrapper, properties?: ClassTable, extension?: boolean): void;
export declare function registerSDKProtocol(usr: string, methods: Record<string, string>): void;
export declare function decodeSDKResult<T = unknown>(result: OneSDKValue): T;
export declare function callSDK<T>(module: string, id: number, receiver: unknown, args: unknown[], hints?: (WireHint | null)[], syncCallbacks?: boolean): T;
type MethodKey<T> = {
    [K in keyof T]-?: T[K] extends (...args: any[]) => any ? K : never;
}[keyof T] & string;
type MethodFunction<T, K extends keyof T> = Extract<T[K], (...args: any[]) => any>;
export declare function callSDKMethodAsync<T extends SDKHandle, K extends MethodKey<T>>(object: T, method: K, ...args: Parameters<MethodFunction<T, K>>): Promise<Awaited<ReturnType<MethodFunction<T, K>>>>;
export declare function callSDKAsync<T>(module: string, id: number, receiver: unknown, args: unknown[], hints?: (WireHint | null)[]): Promise<T>;
export declare function observeSDKProperty<T>(object: SDKHandle, property: string, value: (value: T) => void, error: (error: Error) => void): () => void;
export declare function observeSDK<T>(module: string, id: number, args: unknown[], value: (value: T) => void, error: (error: Error) => void): () => void;
export declare function subscribeSDK<T>(object: SDKHandle, value: (value: T) => void, error: (error: Error) => void): () => void;
export declare function borrowSDKHandle<T>(lease: string): Promise<T | null>;
