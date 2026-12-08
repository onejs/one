export type WidgetData = {
    title: string;
    value: string;
    subtitle: string;
};
export type LiveActivityState = {
    status: string;
    value: string;
};
export type PushTokenEvent = {
    id: string;
    token: string;
};
export type WidgetActionEvent = {
    id: string;
    action: string;
    value: string | null;
    timestampMs: number;
};
