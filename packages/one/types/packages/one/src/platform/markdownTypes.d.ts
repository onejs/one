import type { JSXEnvelope } from "../router/loaderJSXTypes.js";
import type { ReactNode } from 'react';
export type MarkdownBlockRenderer = (source: string) => ReactNode | JSXEnvelope | Promise<JSXEnvelope>;
export type MarkdownProps = {
    source: string;
    className?: string;
    inset?: number | {
        top?: number;
        right?: number;
        bottom?: number;
        left?: number;
    };
    search?: {
        query: string;
        activeIndex?: number;
    };
    streaming?: boolean;
    allowFontScaling?: boolean;
    userSelect?: 'text' | 'none';
    onLinkPress?(url: string): void;
    renderBlock?: MarkdownBlockRenderer;
};
