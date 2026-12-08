import * as d from 'typegpu/data';
import type { TgpuFn } from 'typegpu';
export declare const Instances: (({ mesh, material, count, place, }: {
    mesh: number;
    material: number;
    count: number;
    place: TgpuFn;
}) => import("../index.js").Bundle) & {
    kind: "data";
    id: number;
    fields: {
        mesh: import("../world.js").AssetField;
        material: import("../world.js").AssetField;
        count: d.U32;
    };
};
