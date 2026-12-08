export type SDKEventValueShape = {
    kind: 'number' | 'string' | 'boolean' | 'point' | 'size' | 'description';
} | {
    kind: 'enum';
    cases: readonly string[];
    open?: true;
} | {
    kind: 'optional' | 'array';
    value: SDKEventValueShape;
} | {
    kind: 'object';
    fields: readonly {
        name: string;
        value: SDKEventValueShape;
    }[];
} | {
    kind: 'result';
    value: SDKEventValueShape;
} | {
    kind: 'verification';
} | {
    kind: 'associatedEnum';
    cases: readonly {
        name: string;
        values: readonly SDKEventValueShape[];
    }[];
    open?: true;
};
