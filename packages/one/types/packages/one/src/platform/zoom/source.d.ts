import { ZoomPresentation } from "./layer.js";
import { type ZoomSourceProps } from "./registry.js";
export type { ZoomSourceProps };
export declare function ZoomSource({ id, children }: ZoomSourceProps): import("react").ReactElement<{
    ref?: import("react").Ref<HTMLElement>;
    motion?: object;
}, string | import("react").JSXElementConstructor<any>>;
export declare const Zoom: Readonly<{
    Source: typeof ZoomSource;
    Presentation: typeof ZoomPresentation;
}>;
