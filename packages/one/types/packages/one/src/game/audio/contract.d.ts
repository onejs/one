import type { Vec3Tuple } from "../math.js";
export declare const buses: readonly ['master', 'sfx', 'music', 'ambient', 'ui'];
export type BusName = (typeof buses)[number];
type BusGains = Record<BusName, number>;
export declare const Bus: import("../world.js").Resource<BusGains>;
export declare const Listener: import("../world.js").DataComponent<{
    gain: import("typegpu/data").F32;
}>;
export declare const Source: import("../world.js").DataComponent<{
    clip: import("../world.js").AssetField;
    volume: import("typegpu/data").F32;
    pitch: import("typegpu/data").F32;
    loop: import("../world.js").BoolField;
    playing: import("../world.js").BoolField;
    spatial: import("../world.js").BoolField;
    refDistance: import("typegpu/data").F32;
    maxDistance: import("typegpu/data").F32;
    rolloff: import("typegpu/data").F32;
    bus: import("../world.js").EnumField<"ambient" | "master" | "music" | "sfx" | "ui">;
}>;
export type PlayOptions = {
    at?: Vec3Tuple;
    volume?: number;
    pitch?: number;
    bus?: BusName;
};
export type Cue = {
    clip: number;
    position?: Vec3Tuple;
    volume: number;
    pitch: number;
    bus: number;
};
export type AudioOutput = {
    readonly pending: Cue[];
    setClip(id: number, bytes?: ArrayBuffer): void;
    setBus(gains: Float32Array): void;
    play(cue: Cue): void;
    close(): void;
    tick?(sources: readonly number[]): void;
    acceptCue?(): boolean;
};
export declare function gain(value: number): number;
export declare function rate(value: number): number;
export {};
