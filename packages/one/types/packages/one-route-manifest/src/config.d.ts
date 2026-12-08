import type { RenderMode } from "./routePlatform.js";
export interface RouteOptions {
    mode?: RenderMode;
}
export type RouteConfig = readonly RouteDefinition[];
export type RouteDefinition = {
    kind: 'index' | 'layout';
    file: string;
    options?: RouteOptions;
    children?: RouteConfig;
} | {
    kind: 'route';
    path: string;
    file: string;
    options?: RouteOptions;
    children?: RouteConfig;
} | {
    kind: 'group';
    name: string;
    children: RouteConfig;
} | {
    kind: 'api';
    path: string;
    file: string;
} | {
    kind: 'middleware' | 'document' | 'notFound';
    file: string;
} | {
    kind: 'dir';
    prefix: string;
    directory: string;
};
export declare function index(file: string, options?: RouteOptions): RouteDefinition;
export declare function route(path: string, file: string, children?: RouteConfig): RouteDefinition;
export declare function route(path: string, file: string, options?: RouteOptions, children?: RouteConfig): RouteDefinition;
export declare function layout(file: string, children: RouteConfig, options?: RouteOptions): RouteDefinition;
export declare function group(name: string, children: RouteConfig): RouteDefinition;
export declare function api(path: string, file: string): RouteDefinition;
export declare function middleware(file: string): RouteDefinition;
export declare function document(file: string): RouteDefinition;
export declare function notFound(file: string): RouteDefinition;
export declare function dir(prefixOrDirectory: string, directory?: string): RouteDefinition;
