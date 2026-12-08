import type { KeyboardEventName as EventName, KeyboardEventListener as Listener } from "./keyboardEventTypes.js";
export declare function useKeyboardValues(): Readonly<{
    height: import("./valueContract.js").Value<number>;
    progress: import("./valueContract.js").Value<number>;
    visible: import("./valueContract.js").Value<number>;
}>;
declare function dismiss(): void;
declare function refocus(): void;
declare function onEvent(name: EventName, receive: Listener): () => void;
export declare const Keyboard: Readonly<{
    dismiss: typeof dismiss;
    refocus: typeof refocus;
    onEvent: typeof onEvent;
}>;
export {};
