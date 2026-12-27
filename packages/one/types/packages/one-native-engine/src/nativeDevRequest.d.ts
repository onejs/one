import type { NativeBundle, Revision } from "./types.js";
export declare const deferredRoutePath = "/__one/route.js";
export declare const peachReleasePath = "/native.release";
export declare const deferredRouteNativeRevisionParam = "nativeRevision";
export declare const nativeSwiftInputsParam = "swiftInputs";
export declare function serveDeferredRoute(query: URLSearchParams, bundle: (id: string, epoch: string | null, sequence: string | null, installed: string | null) => Promise<NativeBundle | {
    stale: Revision;
} | undefined>, headers?: Record<string, string>): Promise<Response>;
export declare function isSameOriginDevRequest(request: Request): boolean;
export type NativeSocketData = {
    kind: 'native';
    epoch: string | null;
    sequence: string | null;
    peach: 'ios' | 'android' | false;
};
export declare function nativeDevStatus(root: string, projectName?: string): Response;
export declare function isNativeDevRequest({ pathname, searchParams }: URL): boolean;
