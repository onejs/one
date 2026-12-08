import type { OpenShareContent } from "./types.js";
export type { OpenShareContent } from "./types.js";
export declare function openShare({ title, message, url }: OpenShareContent): Promise<void>;
export declare const Open: Readonly<{
    openShare: typeof openShare;
}>;
