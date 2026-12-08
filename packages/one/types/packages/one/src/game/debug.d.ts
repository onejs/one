import { type Vec3Tuple } from "./math.js";
import { type Ray } from "./scene/input.js";
import type { World } from "./world.js";
type Color = readonly [number, number, number, number];
type Rotation = readonly [number, number, number, number];
export declare function line(world: World, from: Vec3Tuple, to: Vec3Tuple, color?: Color): void;
export declare function ray(world: World, r: Ray, length?: number, color?: Color): void;
export declare function box(world: World, center: Vec3Tuple, size: Vec3Tuple, rotation?: Rotation, color?: Color): void;
export declare function sphere(world: World, center: Vec3Tuple, radius: number, color?: Color): void;
export declare function axes(world: World, entity: number, size?: number): void;
export declare function grid(world: World, { size, step, color, }: {
    size: number;
    step: number;
    color?: Color;
}): void;
export {};
