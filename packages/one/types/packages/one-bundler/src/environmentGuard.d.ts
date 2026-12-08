import type { CompilerPlugin } from "./types.js";
type Guard = 'server-only' | 'client-only' | 'native-only' | 'web-only';
export declare function environmentGuard(options?: {
    disabled?: boolean;
    disableGuards?: readonly Guard[];
}): CompilerPlugin;
export {};
