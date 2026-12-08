import { KeyboardGestureArea } from "./KeyboardGestureArea.android.js";
import type { KeyboardEvent, KeyboardEventName, KeyboardEventListener } from "./keyboardEventTypes.js";

export declare const Keyboard: Readonly<{
    GestureArea: typeof KeyboardGestureArea;
    dismiss(): void;
    refocus(): void;
    onEvent(name: KeyboardEventName, receive: KeyboardEventListener): () => void;
}>;
