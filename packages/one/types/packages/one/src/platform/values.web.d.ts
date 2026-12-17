import { isValue } from "./valueBrand.web.js";
import { useCurrent } from "./valueCurrent.js";
import { morphPath } from "./web/morphPath.js";
import { timeline } from "./web/valueMath.js";
import type { DecayConfig, InterpolationOptions, MotionSource, MotionStyle, SpringConfig, TimingConfig, Value } from "./valueContract.js";
export type { DecayConfig, InterpolationExtrapolation, InterpolationOptions, Keyframe, MotionSource, MotionStyle, RGBA, SpringConfig, TimelineSource, TimingConfig, Value, } from "./valueContract.js";
declare module 'react' {
    interface HTMLAttributes<T> {
        motion?: MotionStyle | undefined;
    }
    interface SVGAttributes<T> {
        motion?: MotionStyle | undefined;
    }
}
type NumberInput = number | Value<number>;
declare function batchValues(update: () => void): void;
export { isValue };
declare const value: <T>(initial: T) => Value<T>;
declare const derive: <T>(compute: () => T) => Value<T>;
declare function interpolate(input: Value<number>, inputRange: readonly number[], outputRange: readonly number[], options?: InterpolationOptions): Value<number>;
declare function timing(to: number, config?: TimingConfig): MotionSource;
declare function spring(to: number, config?: SpringConfig): MotionSource;
declare function decay(velocity: number, config?: DecayConfig): MotionSource;
export declare function useValue<T>(initial: T): Value<T>;
export { useCurrent };
export declare const { useDerive, useDeriveFields, useInterpolate }: {
    useDerive: <T>(compute: () => T, deps: import("react").DependencyList) => Value<T>;
    useDeriveFields: <T extends Record<string, number>>(compute: () => T, deps: import("react").DependencyList) => { readonly [K in keyof T]: Value<number>; };
    useInterpolate: (input: Value<number>, inputRange: readonly number[], outputRange: readonly number[], options?: InterpolationOptions) => Value<number>;
};
export declare const Values: Readonly<{
    value: typeof value;
    derive: typeof derive;
    interpolate: typeof interpolate;
    add: (left: NumberInput, right: NumberInput) => Value<number>;
    subtract: (left: NumberInput, right: NumberInput) => Value<number>;
    multiply: (left: NumberInput, right: NumberInput) => Value<number>;
    divide: (left: NumberInput, right: NumberInput) => Value<number>;
    min: (left: NumberInput, right: NumberInput) => Value<number>;
    max: (left: NumberInput, right: NumberInput) => Value<number>;
    clamp: (input: NumberInput, lower: NumberInput, upper: NumberInput) => Value<number>;
    exp: (input: NumberInput) => Value<number>;
    abs: (input: NumberInput) => Value<number>;
    greaterThan: (left: NumberInput, right: NumberInput) => Value<number>;
    atLeast: (left: NumberInput, right: NumberInput) => Value<number>;
    spring: typeof spring;
    timing: typeof timing;
    decay: typeof decay;
    timeline: typeof timeline;
    morphPath: typeof morphPath;
    batch: typeof batchValues;
}>;
