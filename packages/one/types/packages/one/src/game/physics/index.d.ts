import * as d from 'typegpu/data';
import { type Message, type World } from "../world.js";
import type { Hit } from "../scene/input.js";
type Vec3 = readonly [number, number, number];
declare const phases: readonly ['begin', 'persist', 'end'];
type Collision = {
    readonly a: number;
    readonly b: number;
    readonly phase: (typeof phases)[number];
    readonly point: Vec3;
    readonly normal: Vec3;
    readonly impulse: number;
};
declare const Collision: Message<Collision>;
declare function physicsPlugin({ gravity }?: {
    gravity?: Vec3;
}): import("../index.js").Plugin;
declare function raycast(world: World, ray: {
    origin: Vec3;
    direction: Vec3;
}, { maxDistance }: {
    maxDistance: number;
}): Hit | null;
export declare const Physics: Readonly<{
    plugin: typeof physicsPlugin;
    RigidBody: import("../world.js").DataComponent<{
        type: import("../world.js").EnumField<"dynamic" | "kinematic" | "static">;
        mass: d.F32;
    }>;
    Collider: import("../world.js").DataComponent<{
        shape: import("../world.js").EnumField<"box" | "capsule" | "plane" | "sphere">;
        size: d.Vec3f;
        radius: d.F32;
        height: d.F32;
        friction: d.F32;
        restitution: d.F32;
    }>;
    Velocity: import("../world.js").DataComponent<{
        linear: d.Vec3f;
        angular: d.Vec3f;
    }>;
    raycast: typeof raycast;
    Collision: Message<Collision>;
}>;
export {};
