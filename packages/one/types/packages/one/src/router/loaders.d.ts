import { type RevivedLoaderData } from "./loaderJSX.js";
import type { LoaderMatch } from "../../../one-route-manifest/src/loaders.js";
type Loader = (...args: never[]) => unknown;
type Refetch = {
    refetch(): Promise<void>;
    state: 'idle' | 'loading';
};
export declare function useLoaderState<T extends Loader>(loader: T): Refetch & {
    data: RevivedLoaderData<Awaited<ReturnType<T>>>;
};
export declare function useLoaderState(): Refetch;
export declare function useLoader<T extends Loader>(loader: T): RevivedLoaderData<Awaited<ReturnType<T>>>;
export { refetchLoader } from "./routeRoot.js";
export declare function useMatches(): LoaderMatch[];
export declare function useMatch(routeId: string): LoaderMatch | undefined;
export declare function usePageMatch(): LoaderMatch | undefined;
