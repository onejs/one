import { type ReactElement, type ReactNode, type Ref } from 'react';
import { type Value } from "../values.js";
export interface ZoomSourceProps {
    id: string;
    children?: ReactNode;
}
type RegisteredSource = {
    element: HTMLElement;
    opacity: Value<number>;
    children: ReactNode;
};
type SourceChildProps = {
    ref?: Ref<HTMLElement>;
    motion?: object;
};
export declare function zoomSource(id: string): RegisteredSource | undefined;
export declare function useZoomSource(id: string, children: ReactNode): ReactElement<SourceChildProps, string | import("react").JSXElementConstructor<any>>;
export {};
