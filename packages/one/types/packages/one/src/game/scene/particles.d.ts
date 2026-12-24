import * as d from 'typegpu/data';
import type { TgpuFn } from 'typegpu';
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
export declare const Particles: (({ mesh, material, maxCount, rate, burst, lifetime, space, spawn, step, }: ParticleOptions) => import("../index.js").Bundle[]) & {
    kind: "data";
    id: number;
    fields: {
        maxCount: d.U32;
    };
};
export {};
