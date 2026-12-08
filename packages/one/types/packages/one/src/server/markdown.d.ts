import { type MarkdownOptions } from "./markdownCore.js";
export { readMarkdownFrontmatter, renderMarkdown, renderMarkdownBlock, type MarkdownComponents, type MarkdownHeading, type MarkdownOptions, } from "./markdownCore.js";
export declare function renderMarkdownFile(path: string, options?: MarkdownOptions): Promise<{
    headings: import("./markdownCore.js").MarkdownHeading[];
    content: import("../index.js").JSXEnvelope;
    frontmatter: Record<string, unknown>;
}>;
