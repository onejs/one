import { type Value } from "./values.web.js";
export type WindowValues = Readonly<{
    width: Value<number>;
    height: Value<number>;
}>;
export declare function useWindowSize(): {
    width: number;
    height: number;
};
export declare function useWindowWidthAtLeast(breakpoint: number, enabled?: boolean): boolean;
export declare function useWindowValues(): WindowValues;
