export type ItemEffect = (element: HTMLElement, signal: AbortSignal) => {
    finished: PromiseLike<unknown>;
    cancel(): void;
} | PromiseLike<unknown> | void;
export declare function startItemEffect(effect: ItemEffect | undefined, element: HTMLElement, signal: AbortSignal): Promise<unknown>;
