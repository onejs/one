import { type ReactElement } from 'react';
import { type hitSlopSides, type Scalar } from "./expand.js";
import type { StyleCSSProperties as CSSProperties } from "../jsx.js";
import type { CompiledStyleEntry, StyleSlot } from "./types.js";
export type { StyleSlot };
export { prefix as styleSheetPrefix } from "./sheets.js";
export type ServerStyleSink = {
    collect(atoms: readonly StyleSlot[]): void;
    markEmitted(atoms: readonly StyleSlot[]): void;
};
export declare function setServerStyleSink(sink: ServerStyleSink | undefined): void;
type ConditionalValue<Value> = Value | ({
    default?: Value;
} & {
    [condition: string]: Value | undefined;
});
export type StyleProperties = {
    [Property in keyof CSSProperties]?: ConditionalValue<CSSProperties[Property]>;
} & {
    [variable: `--${string}`]: ConditionalValue<Scalar> | undefined;
} & {
    [Property in keyof HitSlopStyle]?: ConditionalValue<HitSlopStyle[Property]>;
} & {
    borderCurve?: ConditionalValue<'continuous' | 'circular'>;
    appRegion?: ConditionalValue<'none' | 'drag' | 'no-drag'>;
};
type LengthUnit = 'px' | 'cm' | 'mm' | 'q' | 'in' | 'pc' | 'pt' | 'em' | 'rem' | 'ex' | 'rex' | 'cap' | 'rcap' | 'ch' | 'rch' | 'ic' | 'ric' | 'lh' | 'rlh' | `${'' | 's' | 'l' | 'd'}v${'w' | 'h' | 'i' | 'b' | 'min' | 'max'}` | `cq${'w' | 'h' | 'i' | 'b' | 'min' | 'max'}`;
type HitSlopLength = '0' | `${number}${LengthUnit}` | `var(--${string})` | `${'calc' | 'min' | 'max' | 'clamp'}(${string})` | 'inherit' | 'initial' | 'unset' | 'revert' | 'revert-layer';
type HitSlopStyle = {
    '--one-hit-slop'?: number | HitSlopLength | `${HitSlopLength} ${string}`;
} & {
    [Side in (typeof hitSlopSides)[number]]?: number | HitSlopLength;
};
export type InlineStyle = CSSProperties & HitSlopStyle;
export type StylePiece = Piece;
interface Piece {
    readonly className: string;
}
declare class Piece {
    #private;
    constructor(slots: ReadonlyMap<string, StyleSlot>, compiledClassId?: number);
    static slots(piece: Piece): ReadonlyMap<string, StyleSlot>;
    static compiled(piece: Piece): boolean;
    static atoms(piece: Piece): readonly StyleSlot[];
}
export type StyleArgument = StyleProperties | StylePiece | false | null | undefined;
export type StyleInput = StylePiece | InlineStyle | false | null | undefined | readonly StyleInput[];
export declare function configureStyle(config: {
    media: Record<string, string>;
}): void;
export declare function compiledStyle(entries: readonly CompiledStyleEntry[], development?: boolean, compiledClassId?: number): StylePiece;
export declare function style(...inputs: StyleArgument[]): StylePiece;
export declare function compiledStyleComposition(id: number, ...inputs: StyleArgument[]): StylePiece;
export declare function styleTags(list: readonly StyleSlot[] | undefined): ReactElement | null;
export type ResolvedStyle = {
    className?: string;
    style?: InlineStyle;
    atoms?: readonly StyleSlot[];
};
export declare function resolveStyle(input: StyleInput): ResolvedStyle;
