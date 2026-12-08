import { type CSSProperties, type ReactNode, type RefObject } from 'react';
import { type ShaderLiveContent, type ShaderSampling, type ShaderUniforms, type ShaderValue } from "./shaderContract.js";
import type { Value } from "./valueContract.js";
export type ShaderProps = {
    source: string;
    uniforms?: ShaderUniforms;
    animated?: boolean;
    className?: string;
    style?: CSSProperties;
    fallback?: ReactNode;
};
export type ShaderEffectProps = ShaderProps & {
    backdrop?: RefObject<HTMLCanvasElement | null>;
    children?: ReactNode;
    active?: boolean | Value<number>;
    prepare?: boolean;
    overflow?: number;
};
type ShaderEffectContent = Pick<ShaderEffectProps, 'children' | 'active' | 'prepare' | 'overflow'>;
export type ShaderRenderer = {
    draw(data: Float32Array): void;
    dispose(): void;
    setAnimated?(animated: boolean): void;
    bind?(offset: number, value: ShaderValue | null, components: number): void;
    effect?(content: HTMLElement, prepare: boolean, active: boolean | 'auto' | ShaderValue): void;
};
export type ShaderMount = (element: HTMLCanvasElement, wgsl: string, byteLength: number, signal: AbortSignal) => ShaderRenderer | Promise<ShaderRenderer | null> | null;
export type ShaderRasterMount = (element: HTMLImageElement, wgsl: string, byteLength: number, signal: AbortSignal) => Promise<ShaderRenderer | null>;
export declare const ShaderRasterContext: import("react").Context<ShaderRasterMount | null>;
export declare const shaderRasterScheme = "one-shader:";
export declare function ShaderSurface({ source, uniforms, animated, className, style, fallback, sampling, effect, nativeValues, nativeTimeOnly, nativeLayout, liveContent, mount, }: ShaderProps & {
    sampling: ShaderSampling;
    effect?: ShaderEffectContent;
    nativeValues?: boolean;
    nativeTimeOnly?: boolean;
    nativeLayout?: boolean;
    liveContent?: ShaderLiveContent;
    mount: ShaderMount;
}): import("react").JSX.Element;
export {};
