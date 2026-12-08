import { type AppRuntime, type Runtime } from "./routeRoot.js";
import type { Location } from "./navigation.js";
export declare function seedInitialBackStack(runtime: Runtime, prepareRoute?: (location: Location) => Promise<unknown> | undefined): Promise<void>;
export declare function prepareNativeInitialRoute(runtime: AppRuntime, history?: readonly string[]): Promise<void>;
