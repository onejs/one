import { Parent, type World } from "../world.js";
type WorldPose = {
    position: [number, number, number];
    rotation: [number, number, number, number];
    scale: [number, number, number];
};
export declare const propagateHierarchy: import("../index.js").System;
export declare function globalTransform(world: World, id: number): WorldPose;
export declare function relativeTo(world: World, dst: number, src: number, entry: number, exit: number): void;
export { Parent };
