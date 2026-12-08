import type { HapticImpact } from "../platform/haptics/types.js";
import type { SpringConfig } from "../platform/valueContract.js";
export type SkinState = string;
export type StateValue<T> = T | {
    default?: T;
    [state: SkinState]: T | undefined;
};
export type CSSValue = string | number;
export type Point = readonly [x: number, y: number];
export type Edges = readonly [top: number, right: number, bottom: number, left: number];
export type SkinSheet = {
    src: string;
    width: number;
    height: number;
    rendering?: 'pixelated' | 'auto';
};
export type Sprite = {
    sheet: StateValue<string>;
    size: Point;
    at: StateValue<Point>;
};
export type Strip = {
    sheet: StateValue<string>;
    at: Point;
    size: Point;
    step: Point;
    count: number;
    columns?: number;
    value: string;
    min?: number;
    max?: number;
    magnitude?: boolean;
};
export type Frame = {
    sheet: StateValue<string>;
    slice: Edges;
    width?: Edges;
    repeat?: 'stretch' | 'round' | 'space' | 'repeat';
    fill?: boolean;
};
export type Anchor = 'fill' | 'top-left' | 'top' | 'top-right' | 'right' | 'bottom-right' | 'bottom' | 'bottom-left' | 'left' | 'center';
export type SkinStyle = {
    [property: string]: StateValue<CSSValue> | undefined;
};
export type SkinStateBinding = {
    state: string;
    equals?: string | number | boolean;
};
export type ShaderLayer = {
    source: string;
    animated?: boolean;
    effect?: boolean;
    uniforms?: Record<string, number | SkinStateBinding>;
};
export type Layer = {
    slot: 'underlay' | 'overlay';
    anchor?: Anchor;
    offset?: Point;
    size?: Point;
    style?: SkinStyle;
    sprite?: Sprite;
    frame?: Frame;
    shader?: ShaderLayer;
};
export type MotionProfile = {
    kind: 'snap';
} | ({
    kind: 'spring';
} & SpringConfig);
export type SkinSound = {
    src: string;
    volume?: number;
};
export type SkinHaptic = 'selection' | HapticImpact;
export type SkinCue = {
    on: SkinStateBinding;
    sound: string;
    haptic?: SkinHaptic;
} | {
    on: SkinStateBinding;
    sound?: undefined;
    haptic: SkinHaptic;
};
export type CompiledSkinCue = {
    on: SkinStateBinding;
    sound?: SkinSound;
    haptic?: SkinHaptic;
};
export type SkinPart = {
    style?: SkinStyle;
    sprite?: Sprite;
    strip?: Strip;
    frame?: Frame;
    layers?: readonly Layer[];
    motion?: string;
    cues?: readonly SkinCue[];
    shape?: string;
};
export type BitmapFont = {
    sheet: string;
    size: Point;
    rows: readonly string[];
    origin?: Point;
    caseless?: boolean;
    fallback?: string;
};
export type SkinDefinition = {
    name: string;
    layer?: 'theme' | 'skin';
    controls?: 'native' | 'drawn';
    scale?: number;
    sheets?: Record<string, SkinSheet>;
    fonts?: Record<string, BitmapFont>;
    motion?: Record<string, MotionProfile>;
    sounds?: Record<string, SkinSound>;
    parts: Record<string, SkinPart>;
};
export type Skin = Omit<SkinDefinition, 'fonts'> & {
    id: string;
    css: string;
    roles: ReadonlyMap<string, SkinRole>;
    fonts: ReadonlyMap<string, SkinFont>;
};
export type SkinFont = {
    className: string;
    glyph: (character: string) => number;
};
export type SkinRole = {
    className: string;
    underlays: readonly SkinLayer[];
    overlays: readonly SkinLayer[];
    strip?: Strip;
    motion?: MotionProfile;
    cues?: readonly CompiledSkinCue[];
};
export type SkinLayer = {
    className: string;
    shader?: ShaderLayer;
};
