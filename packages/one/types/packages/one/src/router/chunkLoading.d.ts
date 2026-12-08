import { type ComponentType } from 'react';
export declare function isChunkLoadError(error: unknown): boolean;
export declare function handleSkewError(destination?: string): boolean;
export declare function loadWithRetry<T>(load: () => Promise<T>, { attempts, delayMs, delay, onChunkErrorExhausted, }?: {
    attempts?: number;
    delayMs?: number;
    delay?: (ms: number) => Promise<void>;
    onChunkErrorExhausted?: () => boolean;
}): Promise<T>;
export declare function lazyWithRetry<T extends ComponentType<any>>(load: () => Promise<{
    default: T;
}>, options?: Parameters<typeof loadWithRetry>[1]): import("react").LazyExoticComponent<T>;
