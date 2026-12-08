import { type CSSProperties } from 'react';
import { type Init } from "../world.js";
import { Model, Transform } from "./components.js";
import type { FrameStats, Quality } from "./quality.js";
export type ModelViewerPart = Init<typeof Transform.fields> & Pick<Init<typeof Model.fields>, 'material' | 'color'> & {
    mesh: number;
};
export type ModelViewerProps = {
    parts: readonly ModelViewerPart[];
    quality?: Quality;
    style?: CSSProperties;
    onFrame?: (stats: FrameStats) => void;
};
export declare function ModelViewer({ parts, quality, style, onFrame }: ModelViewerProps): import("react").JSX.Element;
