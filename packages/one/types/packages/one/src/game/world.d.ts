import { type NativeWorld, type SharedColumn } from "./nativeStorage.js";
export type NumericFieldKind = 'f32' | 'i32' | 'u32' | 'vec2f' | 'vec3f' | 'vec4f';
export type ExtendedFieldKind = 'enum' | 'bool' | 'entity' | 'asset';
export type FieldKind = NumericFieldKind | ExtendedFieldKind;
export type NumericField<K extends NumericFieldKind = NumericFieldKind> = {
    readonly type: K;
};
export type EnumField<V extends string = string> = {
    readonly type: 'enum';
    readonly variants: readonly V[];
};
export type BoolField = {
    readonly type: 'bool';
};
export type EntityField = {
    readonly type: 'entity';
};
export type AssetField = {
    readonly type: 'asset';
};
export type Field = NumericField | EnumField<string> | BoolField | EntityField | AssetField;
export type Fields = Record<string, Field>;
export declare function enumField<const V extends readonly [string, ...string[]]>(...variants: V): EnumField<V[number]>;
export declare const boolField: BoolField;
export declare const entityField: EntityField;
export declare const assetField: AssetField;
type FieldValue<F extends Field> = F extends EnumField<infer V> ? V : F extends BoolField ? boolean : F extends {
    readonly type: 'vec2f';
} ? readonly [number, number] : F extends {
    readonly type: 'vec3f';
} ? readonly [number, number, number] : F extends {
    readonly type: 'vec4f';
} ? readonly [number, number, number, number] : number;
export interface Vec2 {
    x: number;
    y: number;
    set(x: number, y: number): void;
}
export interface Vec3 {
    x: number;
    y: number;
    z: number;
    set(x: number, y: number, z: number): void;
}
export interface Vec4 {
    x: number;
    y: number;
    z: number;
    w: number;
    set(x: number, y: number, z: number, w: number): void;
}
type FieldAccess<F extends Field> = F extends EnumField<infer V> ? V : F extends BoolField ? boolean : F extends {
    readonly type: 'vec2f';
} ? Vec2 : F extends {
    readonly type: 'vec3f';
} ? Vec3 : F extends {
    readonly type: 'vec4f';
} ? Vec4 : number;
export type Values<S extends Fields> = {
    [K in keyof S]: FieldValue<S[K]>;
};
export type Init<S extends Fields> = {
    [K in keyof S]?: FieldValue<S[K]>;
};
export type Cursor<S extends Fields> = {
    -readonly [K in keyof S]: FieldAccess<S[K]>;
};
type ColumnOf<F extends Field> = F extends {
    readonly type: 'i32';
} ? Int32Array : F extends {
    readonly type: 'u32';
} | EnumField<string> | BoolField | EntityField | AssetField ? Uint32Array : Float32Array;
export type Columns<S extends Fields> = {
    [K in keyof S]: ColumnOf<S[K]>;
};
type Column = Float32Array | Int32Array | Uint32Array;
export type Bundle = {
    readonly id: number;
    readonly value: unknown;
};
export type ChildrenBundle = {
    readonly kind: 'children';
    readonly kids: readonly number[];
};
export type Spawnable = Bundle | ChildrenBundle | (() => Bundle) | readonly Spawnable[] | false | null | undefined;
export type ComponentInfo = {
    kind: 'data';
    id: number;
    name: string;
    fields: Fields;
    defaults: Record<string, unknown>;
    render: boolean;
    assetKeys: string[];
    entityKeys: string[];
} | {
    kind: 'js';
    id: number;
    name: string;
};
export declare const maskWords = 8;
export declare function hasComponentAt(mask: Uint32Array, index: number, id: number): boolean;
export interface DataComponent<S extends Fields = Fields> {
    (init?: Init<S>): Bundle;
    readonly kind: 'data';
    readonly id: number;
    readonly name: string;
    readonly fields: S;
}
export interface JsComponent<T> {
    (value: T): Bundle;
    readonly kind: 'js';
    readonly id: number;
    readonly name: string;
    readonly type?: T;
}
export type AnyComponent = {
    readonly id: number;
    readonly kind: 'data' | 'js';
    readonly name: string;
};
export type Without = {
    readonly not: number;
};
export type AddedFilter = {
    readonly added: number;
};
export type ChangedFilter = {
    readonly changed: number;
};
export type QueryTerm = AnyComponent | Without | AddedFilter | ChangedFilter;
export declare function component<S extends Fields>(fields: S, defaults?: Init<S>, name?: string): DataComponent<S>;
export declare function renderComponent<S extends Fields>(fields: S, defaults: Init<S>, name: string): DataComponent<S>;
export declare function tag(name?: string): DataComponent<Record<never, Field>>;
export declare function js<T>(name?: string): JsComponent<T>;
export declare function Not(comp: AnyComponent): Without;
export declare function Added(comp: AnyComponent): AddedFilter;
export declare function Changed(comp: AnyComponent): ChangedFilter;
export interface Resource<T> {
    readonly kind: 'resource';
    readonly id: number;
    readonly initial: T;
    readonly values: WeakMap<World, {
        value: T;
    }>;
}
export declare function resource<F extends Field>(type: F, initial: FieldValue<F>): Resource<FieldValue<F>>;
export declare function resource<T>(type: 'js', initial: T): Resource<T>;
export interface State<T extends string = string> extends Resource<T> {
    readonly isState: true;
}
export declare function state<T extends string>(initial: T): State<T>;
export declare function inState<T extends string>(s: State<T>, value: T): RunCondition;
export interface Message<T> {
    readonly kind: 'command' | 'event' | 'message';
    readonly id: number;
    readonly handlers: WeakMap<World, (data: T) => void>;
    readonly listeners: WeakMap<World, Set<(data: T) => void>>;
    readonly buffers: WeakMap<World, T[]>;
    readonly readNative?: (world: World, written: readonly T[]) => readonly T[];
}
export declare function message<S extends Fields>(fields: S): Message<Values<S>>;
export declare function message<T>(): Message<T>;
export declare function command<S extends Fields>(fields: S): Message<Values<S>>;
export declare function command<T>(): Message<T>;
export declare function event<S extends Fields>(fields: S): Message<Values<S>>;
export declare function event<T>(): Message<T>;
export declare function watchAssetReferences(world: World, listen: (id: number) => void): () => undefined;
export declare const Schedule: Readonly<{
    readonly Startup: 'startup';
    readonly First: 'first';
    readonly PreUpdate: 'preUpdate';
    readonly FixedUpdate: 'fixedUpdate';
    readonly Update: 'update';
    readonly PostUpdate: 'postUpdate';
    readonly Last: 'last';
}>;
export type ScheduleName = (typeof Schedule)[keyof typeof Schedule];
export type SystemSet = {
    readonly kind: 'set';
    readonly name: string;
};
export declare function set(name: string): SystemSet;
export type RunCondition = (world: World) => boolean;
export type SystemRef = System | SystemSet;
export type SystemOptions = {
    schedule?: ScheduleName;
    inSet?: SystemSet;
    before?: SystemRef | readonly SystemRef[];
    after?: SystemRef | readonly SystemRef[];
    runIf?: RunCondition | readonly RunCondition[];
};
export interface System {
    (world: World, dt: number): void;
    readonly schedule?: ScheduleName;
    readonly inSet?: SystemSet;
    readonly before?: readonly SystemRef[];
    readonly after?: readonly SystemRef[];
    readonly runIf?: readonly RunCondition[];
    readonly stateHook?: {
        readonly state: State<string>;
        readonly value: string;
        readonly phase: 'enter' | 'exit';
    };
}
export declare function system(run: (world: World, dt: number) => void, options?: SystemOptions): System;
export declare function onEnter<T extends string>(s: State<T>, value: T, run: (world: World) => void): System;
export declare function onExit<T extends string>(s: State<T>, value: T, run: (world: World) => void): System;
export type Plugin = {
    readonly kind: 'plugin';
    readonly name: string;
    readonly install: (world: World) => void;
    readonly requires?: readonly Plugin[];
};
export declare function plugin(name: string, install: (world: World) => void, options?: {
    requires?: readonly Plugin[];
}): Plugin;
export declare function prefab<A extends unknown[]>(make: (...args: A) => Spawnable[]): (...args: A) => Spawnable[];
export declare const Name: JsComponent<string>;
export declare const Parent: DataComponent<{
    entity: EntityField;
}>;
export declare function StateScoped<T extends string>(s: State<T>, value: T): Bundle;
export declare function children(...kids: number[]): ChildrenBundle;
export type DataStore = {
    kind: 'data';
    info: Extract<ComponentInfo, {
        kind: 'data';
    }>;
    columns: Record<string, Column>;
    columnsVersion: number;
    shared?: Record<string, SharedColumn>;
    previous?: Record<string, Column>;
    columnAccess?: 'read' | 'write';
    columnExposed: boolean;
    changeSeq: number;
    dirtySlots?: number[];
    dirtyEpoch?: Uint32Array;
    dirtyGen: number;
    dirtyOverflow: boolean;
    addedTick: Uint32Array;
    changedTick: Uint32Array;
};
type Store = DataStore | {
    kind: 'js';
    values: unknown[];
    changeSeq: number;
    addedTick: Uint32Array;
    changedTick: Uint32Array;
};
export declare function markDirtySlot(store: DataStore, index: number): void;
export declare class Row {
    private world;
    index: number;
    id: number;
    private cursors;
    constructor(world: World);
    get<S extends Fields>(comp: {
        readonly kind: 'data';
        readonly id: number;
        readonly fields: S;
    }): Cursor<S>;
    get<T>(comp: JsComponent<T>): T;
    has(comp: AnyComponent): boolean;
}
export type SerializedEntity = {
    readonly components: Record<string, Record<string, unknown>>;
};
export type WorldSnapshot = {
    readonly tick: number;
    readonly entities: readonly SerializedEntity[];
};
export type WorldOptions = {
    seed?: number;
    tick?: number;
    capacity?: number;
    plugins?: readonly Plugin[];
};
export declare class World {
    readonly dt: number;
    capacity: number;
    tick: number;
    time: number;
    alpha: number;
    speed: number;
    private pausedValue;
    version: number;
    changeEpoch: number;
    assetRefEpoch: number;
    assetEdgeEpoch: number;
    readonly assetRefCounts: Map<number, number>;
    assetColumnsExposed: boolean;
    dying: Uint8Array;
    private live;
    private hasChild;
    private generation;
    private mask;
    private storage?;
    private sharedMask?;
    private sharedIds?;
    private entityIds?;
    private free;
    private high;
    private stores;
    private assetStores;
    private jsColumns;
    private queries;
    private queriesByComponent;
    private changed;
    private watchers;
    private commands;
    private events;
    private dirtyMessages;
    private removedMap;
    private addHooks;
    private removeHooks;
    private childLists;
    private pluginsInstalled;
    private schedules;
    private sortedSchedules;
    private setConfigs;
    private stateTransitions;
    private stateHooks;
    private started;
    private pending;
    private removals;
    private stepping;
    private carry;
    private seed;
    private interpolated;
    private rows;
    private rowsUsed;
    private renderDirty;
    private followUpFrame;
    private frameRequests;
    constructor(options?: WorldOptions);
    setSpeed(speed: number): void;
    get paused(): boolean;
    set paused(paused: boolean);
    setPaused(paused: boolean): void;
    requestRender(): void;
    watchFrameRequests(wake: () => void): () => undefined;
    private notifyFrameRequest;
    get needsFrame(): boolean;
    consumeRenderDirty(): boolean;
    random(): number;
    use(...plugins: Plugin[]): this;
    hasPlugin(name: string): boolean;
    get extent(): number;
    entityColumns(): {
        ids: Uint32Array<ArrayBufferLike>;
        mask: Uint32Array<ArrayBufferLike>;
    };
    private setEntityIds;
    get nativeWorld(): NativeWorld | undefined;
    attachNativeWorld(create: (capacity: number) => NativeWorld): NativeWorld;
    idOf(index: number): number;
    alive(id: number): boolean;
    spawn(...items: Spawnable[]): number;
    despawn(id: number, options?: {
        recursive?: boolean;
    }): void;
    add(id: number, bundle: Bundle | (() => Bundle)): void;
    remove(id: number, comp: AnyComponent): void;
    has(id: number, comp: AnyComponent): boolean;
    parent(id: number): number;
    children(id: number): readonly number[];
    ancestors(id: number): IterableIterator<number>;
    descendants(id: number): IterableIterator<number>;
    reparent(child: number, newParent: number): void;
    unparent(child: number): void;
    adjustAssetRef(prev: number, next: number): void;
    syncParentLink(childId: number, oldParent: number, newParent: number): void;
    private unlinkChild;
    entity(id: number): Row;
    row(index: number, id: number): Row;
    find(name: string): Row | undefined;
    onAdd(comp: AnyComponent, cb: (world: World, id: number) => void): () => undefined;
    onRemove(comp: AnyComponent, cb: (world: World, id: number) => void): () => undefined;
    removed(comp: AnyComponent): readonly number[];
    private fireAddHooks;
    private fireRemoveHooks;
    private attach;
    private flush;
    private refresh;
    private grow;
    private storeOf;
    storeState(comp: AnyComponent): Store | undefined;
    trackDirty(comp: DataComponent): DataStore;
    dataStore(id: number): DataStore;
    jsValues(id: number): unknown[];
    forEachReferencedAsset(visit: (assetId: number) => void): void;
    private registerQuery;
    private singleQuery;
    columns<S extends Fields>(comp: DataComponent<S>, access?: 'read'): Columns<S>;
    interpolate<S extends Fields>(comp: DataComponent<S>): Columns<S>;
    query(...terms: QueryTerm[]): IterableIterator<Row>;
    dense(...terms: (AnyComponent | Without)[]): readonly number[];
    count(...terms: (AnyComponent | Without)[]): number;
    private queryFor;
    get<T>(res: Resource<T>): T;
    set<T>(res: Resource<T>, value: T): void;
    enter<T extends string>(s: State<T>, next: T): void;
    watch(res: Resource<unknown>, watch: () => void): () => undefined;
    private notify;
    send<T>(cmd: Message<T>, data: T): void;
    on<T>(cmd: Message<T>, handle: (data: T) => void): void;
    emit<T>(ev: Message<T>, data: T): void;
    listen<T>(ev: Message<T>, listen: (data: T) => void): () => undefined;
    write<T>(msg: Message<T>, data: T): void;
    read<T>(msg: Message<T>): readonly T[];
    private dispatch;
    systems(...list: System[]): void;
    configureSet(schedule: ScheduleName, target: SystemSet, options: Omit<SystemOptions, 'schedule' | 'inSet'>): void;
    private sorted;
    private runSchedule;
    private applyStateTransitions;
    private applyCommands;
    private snapshotInterpolated;
    start(): void;
    step(): void;
    private finishTick;
    private clearMessages;
    advance(seconds: number): void;
    advanceFrame(seconds: number, consumeDirty?: boolean): void;
    run(seconds: number): void;
    runUntil(done: () => boolean, { seconds }?: {
        seconds?: number | undefined;
    }): boolean;
    snapshot(root?: number): WorldSnapshot;
    inspect(id: number, entity?: (target: number) => number): Record<string, Record<string, unknown>>;
    load(snap: WorldSnapshot): number[];
    private touch;
}
export declare function create(options?: WorldOptions): World;
export {};
