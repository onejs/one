export type WireHint = {
    protocol?: string;
    array?: WireHint;
    dictionary?: WireHint;
    fields?: Record<string, WireHint>;
    callback?: {
        out: number[];
    };
};
