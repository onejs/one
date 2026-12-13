import type { Activity } from "../../../native/android/sdk/types/android.app.js";
export declare function javaClass<T>(name: string): T;
export declare function activity(): Activity;
export declare function extend<T extends object>(type: {
    prototype: T;
}, methods: Partial<T> & ThisType<T>, ...args: unknown[]): T;
