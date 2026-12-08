import type { BackgroundTaskInvocation, PendingBackgroundTask } from "./contracts.js";
export type { BackgroundTaskInvocation, BackgroundTaskKind, PendingBackgroundTask, } from "./contracts.js";
interface BackgroundTaskContext extends BackgroundTaskInvocation {
    signal: AbortSignal;
}
export type BackgroundTaskHandler = (task: BackgroundTaskContext) => Promise<void> | void;
export declare const BackgroundTasks: Readonly<{
    defineTask: (identifier: string, handler: BackgroundTaskHandler) => (() => void);
    submit: (identifier: string, options?: {
        earliestBeginDateMs?: number;
        requiresNetworkConnectivity?: boolean;
        requiresExternalPower?: boolean;
    }) => Promise<void>;
    getPending: () => Promise<PendingBackgroundTask[]>;
    cancel: (identifier: string) => void;
}>;
