import { AsyncLocalStorage } from 'node:async_hooks';
type RequestScope = {
    headers?: Headers;
    clientData?: Map<string, unknown>;
};

export declare function setServerData(key: string, value: unknown): void;
export declare function readServerData(): {
    [k: string]: unknown;
} | undefined;
export declare function watchFile(path: string): void;
export declare function trackLoaderDependencies<T>(register: (path: string) => void, run: () => T): T;
export declare function setResponseHeaders(update: (headers: Headers) => void): void;
export declare function runWithRequestContext(run: () => Promise<Response | null>): Promise<Response | null>;
export declare function runWithResponseHeaders<T>(run: (headers: Headers) => T): T;
export declare function appendResponseHeaders(response: Response | null, headers?: Headers): Response | null;
export {};
