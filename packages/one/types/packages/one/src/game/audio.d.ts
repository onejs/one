import { type AssetOptions } from "./assets.js";
import type { PlayOptions } from "./audio/contract.js";
import type { World } from "./world.js";
export { Bus, Listener, Source } from "./audio/contract.js";
export type { BusName, PlayOptions } from "./audio/contract.js";
type ClipSource = ArrayBuffer | string;
export declare function clip(source: ClipSource | (() => Promise<ClipSource>), options?: AssetOptions): number;
export declare function play(world: World, clip: number, options?: PlayOptions): number;
