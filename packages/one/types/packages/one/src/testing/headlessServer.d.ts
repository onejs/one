import { type ReactNode } from 'react';
export { Root, createApp, type CreateHeadlessAppProps } from "./headless.js";
export declare function renderToPixels(element: ReactNode, { width, height, scale, timeoutMs, }: {
    width: number;
    height: number;
    scale?: number;
    timeoutMs?: number;
}): Promise<{
    width: number;
    height: number;
    rgba: Uint8Array;
}>;
