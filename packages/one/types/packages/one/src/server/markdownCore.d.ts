import { renderMarkdownBlock, type MarkdownComponents, type MarkdownHeading, type MarkdownOptions } from "../platform/markdownBlockCore.js";
export { renderMarkdownBlock };
export type { MarkdownComponents, MarkdownHeading, MarkdownOptions };
export declare function readMarkdownFrontmatter(source: string): {
    frontmatter: Record<string, unknown>;
    body: string;
};
export declare function renderMarkdown(source: string, options?: MarkdownOptions): Promise<{
    headings: MarkdownHeading[];
    content: import("../index.js").JSXEnvelope;
    frontmatter: Record<string, unknown>;
}>;
