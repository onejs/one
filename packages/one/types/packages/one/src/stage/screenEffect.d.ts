import type { ShaderProps } from "../platform/ShaderSurface.js";
export type StageScreenEffect = Pick<ShaderProps, 'source' | 'uniforms'>;
export declare function mountScreenEffect(output: OffscreenCanvasRenderingContext2D, effect: StageScreenEffect): Promise<((image: ImageData, time: number, x: number, y: number) => boolean) | undefined>;
