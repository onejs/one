import { Gestures as gestureMethods, type GesturePlan } from "./gesturePlan.js";
export type * from "./gesturePlan.js";
type WebGestures = Readonly<typeof gestureMethods>;
export declare const Gestures: WebGestures;
export declare function useGesture(plan?: GesturePlan): (target: unknown) => (() => void) | undefined;
export declare function attachGesture(element: Element, plan: GesturePlan): import("./gesturePlan.js").GestureAttachment;
