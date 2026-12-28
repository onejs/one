import type { ReadStaticHtml, ReadStaticLoader, WebServerBuild, WebServerModules, WebServerRenderer, WorkerContext } from "./webServerContract.js";
export type { Endpoint, Middleware } from "./webServerContract.js";
export declare const assetPattern: RegExp;
export declare function createWebServer(info: WebServerBuild, modules: WebServerModules, loadRenderer?: () => Promise<WebServerRenderer>, getSetupPromise?: () => Promise<unknown>, onLoaderDependency?: (file: string, dependency: string) => void, publicFile?: (pathname: string, request: Request, env: WorkerContext['env']) => (() => Promise<Response>) | undefined): {
    invalidate(): void;
    fetchWorker(request: Request, read: () => Promise<Response>): Promise<Response>;
    fetch(request: Request, env?: WorkerContext['env'], context?: WorkerContext['executionCtx'], readStaticHtml?: ReadStaticHtml, readStaticLoader?: ReadStaticLoader): Promise<Response | null>;
};
