export type Typeahead = {
    match: (key: string, time: number, labels: string[], current: number) => number | undefined;
    typing: (time: number) => boolean;
    reset: () => void;
};
export declare function isTypeaheadKey(event: {
    key: string;
    ctrlKey: boolean;
    metaKey: boolean;
    altKey: boolean;
}): boolean;
export declare function createTypeahead(timeout?: number): Typeahead;
