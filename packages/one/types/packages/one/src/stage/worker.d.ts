import { type StageScreenEffect } from "./screenEffect.js";
import type { ReactNode } from 'react';
export type { StageScreenEffect } from "./screenEffect.js";
export type StageRuntime = {
    wasm: string;
    fonts: readonly {
        src: string;
        family?: string;
    }[];
    effect?: StageScreenEffect;
};
export declare function onStageMessage(listener: (data: unknown) => void): () => void;
export declare function runStage(app: () => ReactNode, runtime: StageRuntime): void;
