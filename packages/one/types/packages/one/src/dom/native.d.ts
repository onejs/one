import { type Ref } from 'react';
import type { DOMProps, DOMValue } from "./types.js";
type DOMPage = {
    html: string;
} | {
    url: string;
};
type Handle = Record<string, (...args: unknown[]) => Promise<DOMValue | void>>;
export declare function createDOMComponent(entryId: string, page: DOMPage): {
    ({ dom, ref, ...props }: Record<string, unknown> & {
        dom?: DOMProps;
        ref?: Ref<Handle | null>;
    }): import("react").JSX.Element | null;
    displayName: string;
};
export {};
