import { type RefObject } from 'react';
import type { UINavigationController, UISheetPresentationController, UIViewController } from "../../native/apple/sdk/ios-types/UIKit.js";
export type NativeHandleLeases = Readonly<Record<string, string>>;
export type NativeHandleCallback<T> = (handle: T | null) => void;
export type IOSScreenHandles = Readonly<{
    viewController: UIViewController;
    navigationController: UINavigationController | null;
    presentationController: UISheetPresentationController | null;
}>;
export declare function borrowScreenHandles(leases: NativeHandleLeases): Promise<IOSScreenHandles | null>;
export declare function useNativeHandles<T>(source: RefObject<{
    node: number;
} | null> | string, callback: NativeHandleCallback<T> | undefined, borrow: (leases: NativeHandleLeases) => Promise<T | null>): void;
export declare function useNativeHandle<T>(host: RefObject<{
    node: number;
} | null>, callback: NativeHandleCallback<T> | undefined): void;
export declare function useNativeHandleLease<T>(lease: string, callback: NativeHandleCallback<T> | undefined): void;
