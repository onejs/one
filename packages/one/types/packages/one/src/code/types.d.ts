export type CodeScope = 'plain' | 'keyword' | 'string' | 'number' | 'comment' | 'function' | 'type' | 'property' | 'tag' | 'attribute' | 'operator' | 'punctuation' | 'inserted' | 'deleted';
export type HighlightedScope = Exclude<CodeScope, 'plain'>;
export type CodeToken = {
    text: string;
    scope: CodeScope;
};
export type CodeLine = CodeToken[];
export type CodeTheme = {
    name?: string;
    appearance: 'light' | 'dark';
    background: string;
    headerBackground: string;
    border: string;
    foreground: string;
    lineNumber: string;
    highlightLine: string;
    insertedBackground: string;
    insertedHighlight: string;
    deletedBackground: string;
    deletedHighlight: string;
    scopes: Record<HighlightedScope, string>;
};
export type CodeThemeMode = 'auto' | 'light' | 'dark' | CodeTheme;
export type CodeHighlighter = {
    push(chunk: string): CodeLine[];
    flush(): CodeLine[];
    reset(): void;
    dispose(): void;
};
export type DiffFile = {
    path?: string;
    content: string;
    language?: string;
};
export type DiffSpan = {
    text: string;
    changed: boolean;
};
export type DiffLine = {
    type: 'context' | 'add' | 'delete';
    content: string;
    oldLine?: number;
    newLine?: number;
    spans?: DiffSpan[];
    noNewlineAtEnd?: true;
};
export type DiffHunk = {
    header: string;
    oldStart: number;
    oldCount: number;
    newStart: number;
    newCount: number;
    lines: DiffLine[];
};
export type DiffOptions = {
    context?: number;
    intraline?: boolean;
};
