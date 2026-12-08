import type { Value } from "./valueContract.js";
export type ScrollOffsetOutputs = {
    readonly x?: Value<number>;
    readonly y?: Value<number>;
};
export type ScrollOffsetTarget = Value<number> | ScrollOffsetOutputs;
export declare function resolveScrollOffset(target: ScrollOffsetTarget | undefined, axis?: 'x' | 'y'): ScrollOffsetOutputs | undefined;
export declare function useScrollOffsetMount(target: ScrollOffsetTarget | undefined, mount: (node: unknown, outputs: ScrollOffsetOutputs) => () => void): (node: unknown) => (() => void) | undefined;
