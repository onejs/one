export type BackgroundTaskKind = 'refresh' | 'processing';
export interface BackgroundTaskInvocation {
    executionId: string;
    identifier: string;
    kind: BackgroundTaskKind;
}
export interface PendingBackgroundTask {
    identifier: string;
    kind: BackgroundTaskKind;
    earliestBeginDateMs?: number;
    requiresNetworkConnectivity: boolean;
    requiresExternalPower: boolean;
}
