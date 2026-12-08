import type { CodeHighlighter, CodeLine } from "./types.js";
export declare function scanCodeLines(source: string, language?: string): CodeLine[];
export declare function createScannerHighlighter(language?: string): CodeHighlighter;
