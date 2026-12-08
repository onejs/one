import type { KeyboardHandler } from "./typings/hooks.native.js";
import type { KeyboardControllerModule } from "./typings/module.native.js";
export { KeyboardState } from "./keyboardState.js";
export { Keyboard } from "../platform/keyboard.web.js";
export type * from "./typings/index.js";
export declare const KeyboardController: KeyboardControllerModule;
export declare function useKeyboardHandler(_handler: KeyboardHandler, _deps?: unknown[]): void;
type KeyboardValue = {
    value: number;
    get(): number;
    set(value: number | ((value: number) => number)): void;
    modify(modifier?: (value: number) => number, force?: boolean): void;
    addListener(id: number, listener: (value: number) => void): void;
    removeListener(id: number): void;
};
export declare function useAnimatedKeyboard(): {
    height: KeyboardValue;
    state: KeyboardValue;
};
