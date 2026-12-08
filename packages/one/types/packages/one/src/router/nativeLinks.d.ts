export interface OneLinkingConfig {
    scheme?: string | string[];
    prefixes?: string[];
    filter?(url: string): boolean;
}
export declare function nativeRouteHref(url: string, config?: OneLinkingConfig): string | undefined;
