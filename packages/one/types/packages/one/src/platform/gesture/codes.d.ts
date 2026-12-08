export declare const gestureEventType = 5;
export declare const RecognizerKind: {
    readonly tap: 1;
    readonly pan: 2;
    readonly longPress: 3;
    readonly pinch: 4;
    readonly rotation: 5;
    readonly fling: 6;
    readonly manual: 7;
    readonly hover: 8;
    readonly nativeView: 9;
};
export type RecognizerKind = (typeof RecognizerKind)[keyof typeof RecognizerKind];
export declare const GestureState: {
    readonly possible: 0;
    readonly failed: 1;
    readonly began: 2;
    readonly cancelled: 3;
    readonly active: 4;
    readonly ended: 5;
};
export type GestureState = (typeof GestureState)[keyof typeof GestureState];
export declare const RecognizerFlag: {
    readonly disabled: 1;
    readonly cancelsWhenOutside: 2;
    readonly hitSlop: 4;
    readonly avgTouches: 8;
    readonly manualActivation: 16;
    readonly activateOnStart: 32;
    readonly staysWhenOutside: 64;
    readonly uiControl: 128;
    readonly disallowInterruption: 256;
    readonly yieldsToContinuous: 512;
    readonly failsPastTouchSlop: 1024;
    readonly wheel: 2048;
    readonly simultaneousWithScroll: 4096;
};
export declare const Toggle: {
    readonly default: 0;
    readonly on: 1;
    readonly off: 2;
};
export type Toggle = (typeof Toggle)[keyof typeof Toggle];
export declare const TapField: {
    readonly taps: 1;
    readonly maxDurationMs: 2;
    readonly maxDelayMs: 4;
    readonly maxDist: 8;
    readonly maxDeltaX: 16;
    readonly maxDeltaY: 32;
    readonly minPointers: 64;
};
export declare const LongPressField: {
    readonly minDurationMs: 1;
    readonly maxDist: 2;
    readonly pointers: 4;
};
export declare const FlingField: {
    readonly pointers: 1;
    readonly direction: 2;
};
export declare const FlingDirection: {
    readonly right: 1;
    readonly left: 2;
    readonly up: 4;
    readonly down: 8;
};
export declare const PanField: {
    readonly minPointers: 1;
    readonly maxPointers: 2;
    readonly minDist: 4;
    readonly minVelocity: 8;
    readonly minVelocityX: 16;
    readonly minVelocityY: 32;
    readonly activeOffsetX: 64;
    readonly activeOffsetY: 128;
    readonly failOffsetX: 256;
    readonly failOffsetY: 512;
    readonly activateAfterLongPressMs: 1024;
};
export declare const CompositionKind: {
    readonly race: 1;
    readonly exclusive: 2;
    readonly simultaneous: 3;
};
export type CompositionKind = (typeof CompositionKind)[keyof typeof CompositionKind];
