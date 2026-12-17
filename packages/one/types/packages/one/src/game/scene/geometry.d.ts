import { type Geometry } from "./components.js";
export declare function read(mesh: number): Geometry | undefined;
type Rgb = readonly [number, number, number];
type Paint = string | Rgb;
export declare function prism({ sides, radius, top, height, paint, cap, angle, smooth, }: {
    sides?: number;
    radius?: number;
    top?: number;
    height?: number;
    paint?: Paint;
    cap?: Paint;
    angle?: number;
    smooth?: boolean;
}): Geometry;
export declare function box({ size, paint, }: {
    size?: Rgb;
    paint?: Paint;
}): Geometry;
export declare function sphere({ radius, segments, rings, paint, flat, }: {
    radius?: number;
    segments?: number;
    rings?: number;
    paint?: Paint;
    flat?: boolean;
}): Geometry;
export declare function torus({ radius, tube, segments, sides, paint, }: {
    radius?: number;
    tube?: number;
    segments?: number;
    sides?: number;
    paint?: Paint;
}): Geometry;
export declare function plane({ size, segments, paint, }: {
    size?: number;
    segments?: number;
    paint?: Paint;
}): Geometry;
export type Place = {
    position?: Rgb;
    rotation?: Rgb;
    scale?: Rgb | number;
};
export declare function place(geometry: Geometry, { position, rotation, scale }: Place): Geometry;
export declare function merge(...parts: Geometry[]): Geometry;
export {};
