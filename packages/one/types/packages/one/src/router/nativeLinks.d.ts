export interface OneLinkingConfig {
    scheme?: string | string[];
    prefixes?: string[];
    exclude?: string[];
    filter?(url: string): boolean;
}
export declare function nativeRouteHref(url: string, config?: OneLinkingConfig): string | undefined;
