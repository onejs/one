import { type CSSProperties } from 'react';
import { type FrameStats, type Quality } from "./quality.js";
import type { Message, Resource, World } from "../world.js";
export type PresentMode = 'continuous' | 'on-demand';
export type ViewProps = {
    world: World;
    cameras: number | readonly number[];
    quality?: Quality;
    present?: PresentMode;
    onFrame?: (stats: FrameStats) => void;
    onReady?: () => void;
    onError?: (error: Error) => void;
    style?: CSSProperties;
};
export declare function View({ world, cameras, quality, present, onFrame, onReady, onError, style, }: ViewProps): import("react").JSX.Element;
export declare function useResource<T>(world: World, resource: Resource<T>): T;
export declare function useWorldEvent<T>(world: World, event: Message<T>, listen: (data: T) => void): void;
