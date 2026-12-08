import { type OneLinkingConfig } from "../router/nativeLinks.js";
import type { WebAppFlags } from "../../../one-bundler/src/projectOptions.js";
import type { RouteManifest } from "../../../one-route-manifest/src/manifest.js";
export { Root } from "../router/routeContext.js";
export interface CreateHeadlessAppProps {
    routes: Record<string, () => Promise<unknown>>;
    routerRoot: string;
    manifest?: RouteManifest;
    path?: string;
    flags?: WebAppFlags;
    linking?: OneLinkingConfig;
    getSetupPromise?: () => Promise<unknown>;
}
export declare function createApp({ path, linking, flags, routes, routerRoot, manifest, getSetupPromise, }: CreateHeadlessAppProps): Promise<void>;
