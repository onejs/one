type MapOptions = {
    source?: string;
    includeContent?: boolean;
    hires?: boolean | 'boundary';
};
export declare class SourceEdits {
    readonly original: string;
    private first;
    private last;
    private searched;
    private byStart;
    private byEnd;
    private intro;
    private outro;
    constructor(original: string);
    hasChanged(): boolean;
    private split;
    private splitChunk;
    private insert;
    appendLeft(index: number, content: string): this;
    appendRight(index: number, content: string): this;
    prependLeft(index: number, content: string): this;
    prependRight(index: number, content: string): this;
    append(content: string): this;
    prepend(content: string): this;
    overwrite(start: number, end: number, content: string, options?: {
        contentOnly?: boolean;
    }): this;
    remove(start: number, end: number): this;
    move(start: number, end: number, index: number): this;
    slice(start?: number, end?: number): string;
    toString(): string;
    generateMap(options?: MapOptions): {
        version: number;
        sources: string[];
        sourcesContent?: string[] | undefined;
        names: string[];
        mappings: string;
    } & {
        toString: () => string;
    };
}
export declare function editRange(edits: SourceEdits, start: number, end: number, text: string): void;
export {};
