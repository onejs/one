import type { OneRouter } from "./routeTypes.js";
import type { RouteManifest } from "../../../one-route-manifest/src/manifest.js";
export interface SitemapType {
    contextKey: string;
    filename: string;
    href: string | OneRouter.Href;
    isInitial: boolean;
    isInternal: boolean;
    isGenerated: boolean;
    children: SitemapType[];
}
export declare function getSitemap(manifest: RouteManifest): SitemapType;
