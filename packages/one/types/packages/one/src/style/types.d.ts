export type Atom = {
    className: string;
    property: string;
    rule: string;
    bucket: number;
    delivery?: 'development';
};
export type StyleDeclaration = Atom & {
    value: string;
};
export type ExtractedSlot = {
    className: string;
    property: string;
    condition: string;
    value: string;
    delivery: 'stylesheet';
    rule?: undefined;
    bucket?: undefined;
};
export type StyleSlot = Atom | ExtractedSlot;
export type CompiledStyleEntry = readonly [slot: string, className: string, value: string] | readonly [slot: string, className: string, rule: string, bucket: number];
