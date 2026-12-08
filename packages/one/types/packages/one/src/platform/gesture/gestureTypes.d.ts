import type { FlingConfig, HitSlop, LongPressConfig, PanConfig, PeachGestureEvent, PeachRecognizer, RecognizerDesc, TapConfig } from "./gestureContract.js";
export type GestureOptions = {
    enabled?: boolean;
    cancelsWhenOutside?: boolean;
    hitSlop?: Partial<HitSlop>;
    cancelsTouchesInView?: boolean;
    delaysTouchesBegan?: boolean;
    delaysTouchesEnded?: boolean;
    requireToFail?: readonly PeachRecognizer[];
    simultaneousWith?: readonly PeachRecognizer[];
    blocks?: readonly PeachRecognizer[];
    onEvent?: (event: PeachGestureEvent) => void;
};
export type Gesture = {
    readonly kind: 'recognizer';
    readonly descriptor: RecognizerDesc;
    readonly onEvent?: (event: PeachGestureEvent) => void;
};
export type GestureGroup = {
    readonly kind: 'simultaneous' | 'exclusive' | 'race';
    readonly members: readonly [GesturePlan, ...GesturePlan[]];
};
export type GesturePlan = Gesture | GestureGroup;
export type TapOptions = Partial<Omit<TapConfig, 'set'>> & GestureOptions;
export type LongPressOptions = Partial<Omit<LongPressConfig, 'set'>> & GestureOptions;
export type PanOptions = Partial<Omit<PanConfig, 'set'>> & GestureOptions & {
    averageTouches?: boolean;
    manualActivation?: boolean;
};
export type FlingOptions = Partial<Omit<FlingConfig, 'set'>> & GestureOptions;
export type TwoTouchOptions = GestureOptions & {
    manualActivation?: boolean;
};
export type NativeViewOptions = GestureOptions & {
    activateOnStart?: boolean;
    staysWhenOutside?: boolean;
    uiControl?: boolean;
    disallowInterruption?: boolean;
    yieldsToContinuous?: boolean;
};
