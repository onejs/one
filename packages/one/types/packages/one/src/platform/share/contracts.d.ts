export type ShareItemType = 'text' | 'url' | 'file';
export interface ShareItem {
    type: ShareItemType;
    value: string;
}
export interface ShareResult {
    completed: boolean;
    activityType?: string;
}
