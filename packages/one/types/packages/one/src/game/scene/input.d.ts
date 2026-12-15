import * as d from 'typegpu/data';
import { type Vec2Tuple, type Vec3Tuple } from "../math.js";
import { type Message, type Plugin, type World } from "../world.js";
export type Ray = {
    readonly origin: [number, number, number];
    readonly direction: [number, number, number];
};
export type Hit = {
    readonly entity: number;
    readonly point: [number, number, number];
    readonly normal: [number, number, number];
    readonly distance: number;
};
export type PointerPhase = 'down' | 'move' | 'up' | 'cancel';
export type PointerEventData = {
    readonly phase: PointerPhase;
    readonly pointerId: number;
    readonly pointerType: 'mouse' | 'touch' | 'pen';
    readonly button: number;
    readonly buttons: number;
    readonly timeStamp: number;
    readonly viewport: [number, number];
    readonly ray: Ray;
    readonly target: number | null;
    readonly hit: Hit | null;
};
export declare const Pointer: Message<PointerEventData>;
type CameraProjectionSnapshot = {
    readonly viewProj: Float32Array;
    readonly eye: [number, number, number];
    readonly right: [number, number, number];
    readonly up: [number, number, number];
    readonly forward: [number, number, number];
    readonly fov: number;
    readonly orthoHeight: number;
    readonly near: number;
    readonly far: number;
    readonly aspect: number;
    readonly viewOffset: [number, number];
    readonly viewport: [number, number, number, number];
};
type CameraReader = (camera: number) => CameraProjectionSnapshot | undefined;
export declare function registerCameraReader(world: World, read: CameraReader): () => boolean;
export declare function ray(world: World, camera: number, viewport: Vec2Tuple): Ray | null;
export declare function project(world: World, camera: number, point: Vec3Tuple): [number, number] | null;
export declare const OrbitController: import("../world.js").DataComponent<{
    target: d.Vec3f;
    polarRange: d.Vec2f;
    radiusRange: d.Vec2f;
    rotateSpeed: d.F32;
    zoomSpeed: d.F32;
}>;
export type OrbitControlsOptions = {
    target?: Vec3Tuple;
    azimuth?: number;
    polar?: number;
    radius?: number;
    polarRange?: [number, number];
    radiusRange?: [number, number];
    rotateSpeed?: number;
    zoomSpeed?: number;
    autoRotate?: number;
};
export declare function orbitControls(camera: number, options?: OrbitControlsOptions): Plugin;
export declare const sceneHooks: {
    first: Set<(world: World) => void>;
    late: Set<(world: World) => void>;
    animated?: WeakSet<World>;
    afterHierarchy?: (world: World) => void;
    unmount?: (world: World) => void;
    browser?: (world: World, wake: () => void, signal: AbortSignal) => () => boolean;
    native?: (world: World, signal: AbortSignal) => (drain: () => Float32Array) => void;
};
export declare function defaults(): Plugin;
export {};
