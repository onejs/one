import type { InitialRouteData } from "../../../one-route-manifest/src/loaders.js";
type InitialLoaderPayload = Pick<InitialRouteData, 'loaderData' | 'loaderProps' | 'loaderServerData'>;
export declare function onClientLoaderResolve(callback: (payload: InitialLoaderPayload) => unknown): void;
export declare function resolveClientLoader(data?: InitialLoaderPayload): Promise<unknown>;
export {};
