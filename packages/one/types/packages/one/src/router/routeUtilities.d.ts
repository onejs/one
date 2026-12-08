export type Endpoint = (request: Request) => Response | string | object | null;
export declare function isResponse(value: unknown): value is Response;
interface RouteState {
    readonly routes: readonly {
        params?: object;
        state?: RouteState;
    }[];
}
export declare function removeParams<T extends RouteState>(state: T, paramNames: string[]): T;
export declare function normalizeHref(href: string): string;
export declare function normalizeRoutePattern(pattern: string): string;
export declare function matchRoutePattern(pattern: string, pathname: string): boolean;
export {};
