import { GestureState } from "./gesture/codes.js";
import type { GestureSource, PeachGestureEvent } from "./gesture/gestureContract.js";
export type { GestureSource } from "./gesture/gestureContract.js";
import type { Gesture as Declaration, GestureOptions as CoreOptions, GesturePlan as DeclarationPlan, TapOptions, LongPressOptions, PanOptions, TwoTouchOptions, FlingOptions, NativeViewOptions } from "./gesture/gestureTypes.js";
export type Point = {
    x: number;
    y: number;
};
export type GestureEvent = {
    x: number;
    y: number;
    windowX: number;
    windowY: number;
    translation: Point;
    delta: Point;
    velocity: Point;
    focal: Point;
    scale: number;
    rotation: number;
    pointers: number;
    inside: boolean;
    source: GestureSource;
    durationMs: number;
};
export type Pointer = {
    id: number;
    x: number;
    y: number;
    windowX: number;
    windowY: number;
};
export type PointerBatch = {
    phase: 'down' | 'move' | 'up' | 'cancel';
    pointers: Pointer[];
    changed: Pointer[];
};
export type ScrollGestureTarget = {
    readonly kind: 'gesture-scroll';
};
export type GestureScroll = {
    readonly offset: Point;
    hold(offset?: Partial<Point>): void;
    release(): void;
};
export type GestureControl = {
    activate(): void;
    fail(): void;
    end(): void;
    scroll(axis: 'x' | 'y'): GestureScroll | null;
};
type GestureHandlers = {
    onBegin?(event: GestureEvent): void;
    onStart?(event: GestureEvent): void;
    onChange?(event: GestureEvent): void;
    onEnd?(event: GestureEvent, success: boolean): void;
    onFinalize?(event: GestureEvent, success: boolean): void;
    onPointers?(batch: PointerBatch, control: GestureControl): void;
    onPointersBeforeStart?(batch: PointerBatch, control: GestureControl): void;
};
export declare const gestureOutputKeys: readonly ['translationX', 'translationY', 'velocityX', 'velocityY', 'scale', 'rotation', 'focalX', 'focalY', 'state'];
type GestureOutput = {
    sampleGesture(value: number): void;
};
export type GestureOutputs = Partial<Record<(typeof gestureOutputKeys)[number], GestureOutput>>;
export type GestureWheelEvent = {
    x: number;
    y: number;
    windowX: number;
    windowY: number;
    deltaX: number;
    deltaY: number;
    axisLock: 'x' | null;
    shiftKey: boolean;
    altKey: boolean;
    preventDefault(): void;
};
export type WheelPanOptions = {
    lockHorizontal?: boolean;
    shouldConsume?: (event: GestureWheelEvent) => boolean;
};
type Range = readonly [lower: number | undefined, upper: number | undefined];
type ChangeThresholds = {
    translationX?: Range;
    translationY?: Range;
};
type GestureOptions = GestureHandlers & {
    outputs?: GestureOutputs;
    changeThresholds?: ChangeThresholds;
    wheel?: boolean | WheelPanOptions;
    simultaneousWith?: readonly [ScrollGestureTarget];
};
type CommonOptions = Omit<CoreOptions, 'onEvent' | 'requireToFail' | 'simultaneousWith' | 'blocks'> & Omit<GestureOptions, 'wheel'>;
export type Gesture = {
    readonly kind: 'gesture';
    readonly declaration: Declaration;
    readonly handlers: GestureHandlers;
    readonly outputs?: GestureOutputs;
    readonly changeThresholds?: ChangeThresholds;
    readonly wheel?: boolean | WheelPanOptions;
    readonly custom?: CustomGesture;
};
export type GestureGroup = {
    readonly kind: 'simultaneous' | 'exclusive' | 'race';
    readonly members: readonly [GesturePlan, ...GesturePlan[]];
};
export type GesturePlan = Gesture | GestureGroup;
type CustomInput = {
    next(): Promise<PointerBatch>;
} & GestureControl;
type CustomGesture = (input: CustomInput) => Promise<void>;
type Options<T> = Omit<T, 'onEvent' | 'requireToFail' | 'simultaneousWith' | 'blocks'> & Omit<GestureOptions, 'wheel'>;
export declare function flatten(plan: GesturePlan, into?: Gesture[]): Gesture[];
export declare function declarations(plan: GesturePlan): DeclarationPlan;
export type GestureSample = Omit<PeachGestureEvent, 'type' | 'surface' | 'node' | 'timeMs' | 'recognizer'>;
export type Slot = {
    previous: GestureEvent | null;
    state: GestureState;
    custom?: {
        queue: PointerBatch[];
        waiting?: (batch: PointerBatch) => void;
        running: boolean;
    };
};
export declare function deliver(handlers: GestureHandlers, slot: Slot, input: GestureSample, update?: boolean): void;
export declare function publishGestureOutputs(outputs: GestureOutputs, sample: GestureSample, batch: (update: () => void) => void): void;
export declare function deliverSample(gesture: Gesture, slot: Slot, sample: GestureSample, batch: (update: () => void) => void): void;
export declare function dispatchPointers(slot: Slot, gesture: Gesture, batch: PointerBatch, control: (pointers: number) => GestureControl): void;
type MountPlan = (target: unknown, plan: GesturePlan, current: () => Gesture[]) => () => void;
export type GestureAttachment = {
    update(plan: GesturePlan): void;
    dispose(): void;
};
export declare function attachGesturePlan(mount: MountPlan, target: unknown, plan: GesturePlan): GestureAttachment;
export declare function useGesturePlan(plan: GesturePlan | undefined, mount: MountPlan): (target: unknown) => (() => void) | undefined;
export declare function createSlot(gesture: Gesture): Slot;
export declare const Gestures: Readonly<{
    scroll: ScrollGestureTarget;
    tap: (options?: Options<TapOptions>) => Gesture;
    longPress: (options?: Options<LongPressOptions>) => Gesture;
    pan: (options?: Options<PanOptions> & {
        wheel?: boolean | WheelPanOptions;
    }) => Gesture;
    pinch: (options?: Options<TwoTouchOptions> & {
        wheel?: boolean;
    }) => Gesture;
    rotation: (options?: Options<TwoTouchOptions>) => Gesture;
    fling: (options?: Options<FlingOptions>) => Gesture;
    hover: (options?: Options<CoreOptions>) => Gesture;
    native: (options?: Options<NativeViewOptions>) => Gesture;
    custom: (run: CustomGesture, options?: CommonOptions) => Gesture;
    simultaneous: (...members: [GesturePlan, ...GesturePlan[]]) => GestureGroup;
    exclusive: (...members: [GesturePlan, ...GesturePlan[]]) => GestureGroup;
    race: (...members: [GesturePlan, ...GesturePlan[]]) => GestureGroup;
}>;
