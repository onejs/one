import { type CreateAppProps } from "./webApp.js";
import type { Href } from "./routeTypes.js";
import type { ReactNode } from 'react';
export declare function getURL(): string;
export declare function useHeaderHeight(): number;
export declare function useTabBarHeight(): number;
export declare function Head({ children }: {
    children?: ReactNode;
}): ReactNode;
export declare function redirect(path: Href, status?: number): Response | undefined;
export declare function createApp(options: CreateAppProps): Promise<void>;
export declare function createServerApp(options: CreateAppProps): Promise<ReturnType<typeof import("./serverDocument.js").createServerApp>>;
export declare function setResponseHeaders(update: (headers: Headers) => void): Promise<void>;
export declare function getServerData(key: string): unknown;
export { setServerData, watchFile } from "../../../one-bundler/src/requestContext.js";
export * from "./index.js";
export * from "../commands/index.js";
export { render } from "./webApp.js";
