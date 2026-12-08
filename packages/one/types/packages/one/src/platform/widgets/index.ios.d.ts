import { activityContentState, type ActivityView } from "./view.js";
import type { LiveActivityState, PushTokenEvent, WidgetActionEvent, WidgetData } from "./types.js";
import type { ReactNode } from 'react';
export { WidgetUI, type ActivityContentState, type WidgetStyle, type ActivityView, } from "./view.js";
export type * from "./types.js";
export declare const Widgets: Readonly<{
    write(data: WidgetData): Promise<void>;
    writeView(view: ReactNode): Promise<void>;
    claimActions(): Promise<WidgetActionEvent[]>;
    onAction(listener: (event: WidgetActionEvent) => void): () => void;
}>;
export declare const LiveActivities: Readonly<{
    contentState: typeof activityContentState;
    start(title: string, state: LiveActivityState, push?: boolean): Promise<string>;
    startView(title: string, view: ActivityView, push?: boolean, url?: string): Promise<string>;
    update(id: string, state: LiveActivityState): Promise<void>;
    updateView(id: string, view: ActivityView): Promise<void>;
    end(id: string): Promise<void>;
    pushToken(id: string): Promise<string | null>;
    onPushToken(listener: (event: PushTokenEvent) => void): () => void;
}>;
