import type { NativeSourceViewProp } from "../../../one-bundler/src/nativeSourceContract.js";
import type { RouteManifest, RoutePlatform } from "../../../one-route-manifest/src/manifest.js";
export type RouteLanguage = 'typescript' | 'swift' | 'kotlin';
export interface FrameworkRoute {
    file: string;
    contextKey: string;
    language: RouteLanguage;
    layout: boolean;
    name: string;
    path: string;
    params: {
        name: string;
        deep: boolean;
    }[];
    nativeView?: string;
    nativeViewProps?: NativeSourceViewProp[];
    parentLayout?: string;
}
export interface GenerateOptions {
    root: string;
    routesDirectory?: string;
    platform?: RoutePlatform;
    outputDirectory?: string;
    kotlinPackage?: string;
}
export interface GeneratedFramework {
    routes: FrameworkRoute[];
    routerRoot: string;
    sourceRouterRoot: string;
    swift: string;
    kotlin: string;
    nativeEntry?: string;
    nativeApp?: string;
    manifest: RouteManifest;
    serverFiles: Record<string, string>;
}
