export declare const Urgent = 1;
export declare const Transition = 2;
export declare const Store = 4;
export declare const Default = 8;
export type Lane = typeof Urgent | typeof Transition | typeof Store | typeof Default;
export declare const Held = 16;
export declare function laneRecord(): Record<Lane | typeof Held, number>;
export type Update<T> = {
    lane: Lane | typeof Held | 0;
    value: T;
};
export type Queue<T> = {
    pending: Update<T>[];
    rendered: unknown;
};
export type QueueState<S, T> = {
    queue: Queue<T>;
    state: S;
    baseState: S;
    base: readonly Update<T>[];
    consumed: number;
};
export declare function createQueue<S, T>(state: S): QueueState<S, T>;
export declare function updateQueue<S, T>(previous: QueueState<S, T>, lane: Lane, apply: (state: S, update: T) => S): QueueState<S, T>;
export declare function commitQueue<S, T>(state: QueueState<S, T>): void;
