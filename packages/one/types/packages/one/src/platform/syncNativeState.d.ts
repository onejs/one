import { type SyncState } from "./syncStore.js";
export type NativeState<T> = SyncState<T>;
export declare function useNativeState<T>(initial: T): NativeState<T>;
export declare function syncHandleOf<T>(value: T | SyncState<T> | undefined): SyncState<T> | null;
export declare function useSyncValue<T>(value: T | SyncState<T>): T;
export declare function useSyncValue<T>(value: T | SyncState<T> | undefined): T | undefined;
