export type Scalar = string | number;
export declare const hitSlopSides: readonly ['--one-hit-slop-top', '--one-hit-slop-right', '--one-hit-slop-bottom', '--one-hit-slop-left'];
export declare function isHitSlopSide(property: string): boolean;
export declare function splitComponents(value: string): string[];
export declare function expandProperty(property: string, value: Scalar): Record<string, Scalar> | undefined;
