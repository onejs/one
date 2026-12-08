import { type DependencyList, type Ref } from 'react';
import type { DOMValue } from "./types.js";
export type { DOMAction, DOMError, DOMErrorEvent, DOMImperativeHandle, DOMLoadEvent, DOMProps, DOMValue, } from "./types.js";
export declare function useDOMImperativeHandle<T extends {
    [Key in keyof T]: (...args: never[]) => Promise<DOMValue | void>;
}>(ref: Ref<T> | undefined, factory: () => T, deps: DependencyList): void;
