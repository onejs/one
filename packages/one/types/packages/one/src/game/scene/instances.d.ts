import * as d from 'typegpu/data';
import type { TgpuFn } from 'typegpu';
export declare const Instances: (({ mesh, material, count, place, }: {
    mesh: number;
    material: number;
    count: number | {
        buffer: number;
        offset?: number;
    };
    place: TgpuFn;
}) => import("../index.js").Bundle) & {
    kind: "data";
    id: number;
    fields: {
        mesh: import("../world.js").AssetField;
        material: import("../world.js").AssetField;
        count: d.U32;
        countBuffer: import("../world.js").AssetField;
        countOffset: d.U32;
    };
};
