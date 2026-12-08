import type { DecayConfig, InterpolationOptions, Keyframe, SpringConfig, TimelineOptions, TimelineSource } from "../valueContract.js";
export type ResolvedBrowserSpring = {
    from: number;
    to: number;
    stiffness: number;
    damping: number;
    mass: number;
    velocity: number;
    durationMs: number;
};
export type ResolvedBrowserDecay = {
    readonly mode: 'rest';
    readonly to: number;
    readonly durationMs: 0;
} | {
    readonly mode: 'spring';
    readonly spring: ResolvedBrowserSpring;
    readonly to: number;
    readonly durationMs: number;
} | {
    readonly mode: 'free';
    readonly from: number;
    readonly distanceScale: number;
    readonly rate: number;
    readonly to: number;
    readonly durationMs: number;
    readonly clamp?: readonly [number, number];
} | {
    readonly mode: 'rubber-band';
    readonly from: number;
    readonly distanceScale: number;
    readonly rate: number;
    readonly hitMs: number;
    readonly bounce: ResolvedBrowserSpring;
    readonly to: number;
    readonly durationMs: number;
};
export declare function sampleTiming(from: number, to: number, elapsedMs: number, durationMs: number, easing: readonly [number, number, number, number]): number;
export declare function timeline(frames: readonly Keyframe[], { iterations, direction }?: TimelineOptions): TimelineSource;
export declare function timelinePool(source: TimelineSource, clock: number): number[];
export declare function sampleTimeline(source: TimelineSource, elapsedMs: number): number;
export declare function resolveSpring(from: number, to: number, config: SpringConfig): ResolvedBrowserSpring;
export declare function sampleSpring(elapsedMs: number, spring: ResolvedBrowserSpring): number;
export declare function resolveDecay(from: number, velocity: number, config?: DecayConfig): ResolvedBrowserDecay;
export declare function sampleDecay(elapsedMs: number, decay: ResolvedBrowserDecay): number;
export declare function validateInterpolation(inputRange: readonly number[], outputRange: readonly number[]): void;
export declare function sampleInterpolation(x: number, inputRange: readonly number[], outputRange: readonly number[], options: InterpolationOptions): number;
