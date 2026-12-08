import * as d from 'typegpu/data';
import { type Message, type Resource } from "./world.js";
export type KeyEvent = {
    readonly phase: 'down' | 'up';
    readonly code: string;
    readonly repeat: boolean;
};
export declare const Key: Message<KeyEvent>;
export type Keys = {
    pressed(code: string): boolean;
    justPressed(code: string): boolean;
    justReleased(code: string): boolean;
};
export declare const keys: Resource<Keys>;
declare const buttonNames: readonly ['south', 'east', 'west', 'north', 'leftShoulder', 'rightShoulder', 'leftTrigger', 'rightTrigger', 'select', 'start', 'leftStick', 'rightStick', 'up', 'down', 'left', 'right', 'home'];
declare const axisNames: readonly ['leftX', 'leftY', 'rightX', 'rightY'];
export type GamepadButton = (typeof buttonNames)[number];
export type GamepadAxis = (typeof axisNames)[number];
export declare const Gamepad: import("./world.js").DataComponent<{
    index: d.U32;
    deadzone: d.F32;
    axes: d.Vec4f;
    triggers: d.Vec2f;
    buttons: d.U32;
    connected: import("./world.js").BoolField;
}>;
export type ActionMap = Readonly<Record<string, {
    type: 'axis';
    keys?: readonly [string, string];
    gamepadAxis?: GamepadAxis;
    gamepadTriggers?: boolean;
} | {
    type: 'button';
    keys?: readonly string[];
    gamepadButton?: GamepadButton;
}>>;
export type ButtonState = {
    pressed: boolean;
    justPressed: boolean;
    justReleased: boolean;
};
export type ActionValues<M extends ActionMap> = {
    readonly [K in keyof M]: M[K] extends {
        type: 'axis';
    } ? number : Readonly<ButtonState>;
};
export declare function actions<const M extends ActionMap>(map: M): Resource<ActionValues<M>>;
export declare function installInput(): void;
export declare function createInput(): Readonly<{
    Key: Message<KeyEvent>;
    keys: Resource<Keys>;
    Gamepad: import("./world.js").DataComponent<{
        index: d.U32;
        deadzone: d.F32;
        axes: d.Vec4f;
        triggers: d.Vec2f;
        buttons: d.U32;
        connected: import("./world.js").BoolField;
    }>;
    actions: typeof actions;
}>;
export {};
