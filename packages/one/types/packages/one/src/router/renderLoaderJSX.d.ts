import * as React from 'react';
import type { JSXEnvelope } from "./loaderJSXTypes.js";
type SlotProps = {
    name: string;
    children?: React.ReactNode;
    [key: string]: unknown;
};
export declare function JSXSlot(_props: SlotProps): React.ReactElement;
export declare function ClientFallback(_props: {
    fallback: React.ReactNode;
    children?: React.ReactNode;
}): React.ReactElement;
export declare function renderJSX(element: React.ReactNode): Promise<JSXEnvelope>;
export {};
