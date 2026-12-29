import { createWebEntry } from "../../one-bundler/src/webEntry.js";
import type { NativeDevRoutes } from "./server.js";
import type { CompilerPlugin } from "../../one-bundler/src/types.js";
export declare function createWebDevServer(options: {
    root: string;
    routerRoot?: string;
    oneOptions?: Parameters<typeof createWebEntry>[0]['oneOptions'];
    flags?: Parameters<typeof createWebEntry>[0]['flags'];
    cacheDir: string;
    bun?: string;
    host?: string;
    port?: number;
    watch?: boolean;
    serverUrl?: string;
    publicDir?: string;
    clientEnvironment?: Record<string, string>;
    serverEnvironment?: Record<string, string>;
    clientPlugins?: readonly CompilerPlugin[];
    serverPlugins?: readonly CompilerPlugin[];
    renderer?: string;
    request?: (request: Request) => Response | undefined | Promise<Response | undefined>;
    documentHeaders?: HeadersInit;
    native?: {
        platform: 'ios' | 'macos' | 'android' | 'windows';
        start(serverUrl: string): Promise<NativeDevRoutes>;
    };
}): Promise<{
    url: URL;
    close(): Promise<void>;
}>;
