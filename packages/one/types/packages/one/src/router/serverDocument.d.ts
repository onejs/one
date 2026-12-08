import { AsyncLocalStorage } from 'node:async_hooks';
import { type RootProps } from "./routeContext.js";
import type { WebClientAssets } from "../../../one-bundler/src/types.js";
import type { InitialRouteData, LoaderProps } from "../../../one-route-manifest/src/loaders.js";
type CollectedStyles = {
    byBucket: Map<number, Map<string, string>>;
    emitted: Set<string>;
};

type DocumentProps = InitialRouteData & {
    notFound?: boolean;
    loaderProps: LoaderProps;
    preloads?: readonly string[];
    bootstrapPreloads?: WebClientAssets['bootstrapPreloads'];
};
export declare function createServerApp(options: Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'> & {
    getSetupPromise?: () => Promise<unknown>;
}): {
    render(props: DocumentProps): Promise<string>;
    renderStream(props: DocumentProps): Promise<ReadableStream<Uint8Array<ArrayBufferLike>>>;
};
export {};
