import * as d from 'typegpu/data';
import type { TgpuFn } from 'typegpu';
export type ParticleProgram = {
    source: number;
    compute: string;
    placement: string;
    layout: GPUVertexBufferLayout;
};
type ParticleOptions = {
    mesh?: number;
    material: number;
    maxCount: number;
    rate?: number;
    burst?: number;
    lifetime?: number;
    space?: 'local' | 'world';
    spawn: TgpuFn;
    step: TgpuFn;
};
export declare const Particles: (({ mesh, material, maxCount, rate, burst, lifetime, space, spawn, step, }: ParticleOptions) => import("../index.js").Bundle) & {
    kind: "data";
    id: number;
    fields: {
        mesh: import("../world.js").AssetField;
        material: import("../world.js").AssetField;
        maxCount: d.U32;
    };
};
export {};
