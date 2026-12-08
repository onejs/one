import { resolveScrollOffset, type ScrollOffsetOutputs, type ScrollOffsetTarget } from "./scrollOffsetPlan.js";
export type { ScrollOffsetOutputs, ScrollOffsetTarget };
export { resolveScrollOffset };
export declare function mountScrollOffset(target: unknown, outputs: ScrollOffsetOutputs, inset?: {
    readonly x?: number;
    readonly y?: number;
}): () => void;
export declare function useScrollOffset(target: ScrollOffsetTarget | undefined): (node: unknown) => (() => void) | undefined;
