import { type LoaderProps } from "../../../one-route-manifest/src/loaders.js";
import { type ComponentType, type ReactNode } from 'react';
export type { NativeAppManifest } from "../../../one-bundler/src/projectOptions.js";
export interface NativeRouteRequest {
    id: string;
    route: string;
    path: string;
    params: string;
    visible: boolean;
}
export interface NativeRouteBridge {
    observe(callback: (requests: NativeRouteRequest[]) => void): () => void;
    navigate(operation: string, path: string): Promise<void>;
}
export interface NativeRouteModule {
    default: ComponentType;
    loader?: (props: LoaderProps) => unknown;
}
export declare function useRouter(): {
    push(path: string): Promise<void>;
    replace(path: string): Promise<void>;
    back(): Promise<void>;
};
export declare function useParams(): Record<string, string | string[]>;
export declare function usePathname(): string;
export declare function useLoader<Loader extends (...args: never[]) => unknown>(loader: Loader): Awaited<ReturnType<Loader>>;
export declare function useLoaderState<Loader extends (...args: never[]) => unknown>(loader: Loader): {
    data: Awaited<ReturnType<Loader>>;
    state: 'idle' | 'loading';
    refetch(): Promise<void>;
};
export declare function NativeRouteHost({ app: App, bridge, modules, loaderURL, }: {
    app: ComponentType;
    bridge: NativeRouteBridge;
    modules: Record<string, () => Promise<NativeRouteModule>>;
    loaderURL(href: string): string;
}): import("react").JSX.Element;
export declare function NativeRouteSurfaces({ bridge, modules, loaderURL, portal: Portal, }: {
    bridge: NativeRouteBridge;
    modules: Record<string, () => Promise<NativeRouteModule>>;
    loaderURL(href: string): string;
    portal: ComponentType<{
        hostName: string;
        name: string;
        style: {
            flex: number;
            display: 'flex' | 'none';
        };
        children: ReactNode;
    }>;
}): import("react").JSX.Element;
export declare function NativeRoutePage({ request, bridge, modules, loaderURL, }: {
    request: NativeRouteRequest;
    bridge: Pick<NativeRouteBridge, 'navigate'>;
    modules: Record<string, () => Promise<NativeRouteModule>>;
    loaderURL(href: string): string;
}): import("react").JSX.Element | null;
