declare const enum Op {
    AddColumn = 0,
    Column = 1,
    Grow = 2,
    CommitTick = 3
}
export interface ColumnView<T extends ArrayBufferView> {
    new (buffer: ArrayBufferLike, byteOffset?: number, length?: number): T;
    readonly BYTES_PER_ELEMENT: number;
}
export type WorldFeature = 0 | 1 | 2 | 3 | 4;
export interface NativeWorld {
    readonly index16?: boolean;
    (op: Op.AddColumn, component: number, field: number, stride: number, flags: number): number;
    <T extends ArrayBufferView>(op: Op.Column, column: number, type: ColumnView<T>): ArrayBuffer | T;
    (op: Op.Grow, capacity: number): void;
    (op: Op.CommitTick, tick: number, dirtyRanges: Uint32Array): void;
    (op: 4, id: number, asset: Uint32Array): void;
    (op: 5, dt: number, commands: Uint32Array): void;
    (op: 6, feature: WorldFeature): Promise<void> | void;
}

export declare const entityComponent = 4294967295;
export declare class SharedColumn {
    readonly index: number;
    readonly stride: number;
    first: number;
    end: number;
    exposed: boolean;
    source?: ArrayBufferView;
    constructor(index: number, stride: number);
    mark(index: number): void;
}
export declare class NativeStorage {
    readonly native: NativeWorld;
    private capacity;
    private rendered;
    private ranges;
    private started;
    static create(capacity: number, create?: ((capacity: number) => NativeWorld) | undefined): NativeStorage | undefined;
    private constructor();
    add(component: number, field: number, stride: number, render: boolean): SharedColumn;
    view<T extends ArrayBufferView>(column: SharedColumn, type: ColumnView<T>): T;
    grow(capacity: number): void;
    copy(column: SharedColumn, source: ArrayBufferView, first?: number, end?: number): void;
    start(tick: number): void;
    commit(tick: number): void;
}
export {};
