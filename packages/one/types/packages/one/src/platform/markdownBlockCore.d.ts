import type { ComponentType, ReactNode } from 'react';
export type MarkdownComponents = Readonly<Record<string, ComponentType<any>>>;
export type MarkdownOptions = {
    components?: MarkdownComponents;
    renderCode?: (source: string, language: string | undefined) => ReactNode | Promise<ReactNode>;
};
export type MarkdownHeading = {
    id: string;
    title: string;
    level: number;
};
export declare function createMarkdownRenderer(options: MarkdownOptions): {
    render: (source: string, depth?: number) => ReactNode[];
    headings: MarkdownHeading[];
};
export declare function renderMarkdownContent(source: string, options: MarkdownOptions): Promise<{
    headings: MarkdownHeading[];
    content: import("../index.js").JSXEnvelope;
}>;
export declare function renderMarkdownBlock(source: string, options: MarkdownOptions): Promise<import("../index.js").JSXEnvelope>;
