export interface ShareTargetSharedFile {
    url: string;
    name: string;
    mimeType: string;
    byteCount: number;
}
export type ShareTargetItem = {
    kind: 'text';
    text: string;
} | {
    kind: 'url';
    url: string;
} | {
    kind: 'file';
    file: ShareTargetSharedFile;
};
export interface ShareTargetDraft {
    id: string;
    destinationId: string | null;
    text: string;
    createdAt: number;
    pendingDelivery: boolean | null;
    items: ShareTargetItem[];
}
export interface NativeShareTargetItem {
    text?: string;
    url?: string;
    file?: ShareTargetSharedFile;
}
export interface NativeShareTargetDraft {
    id: ShareTargetDraft['id'];
    destinationId?: string;
    text: ShareTargetDraft['text'];
    createdAt: ShareTargetDraft['createdAt'];
    pendingDelivery?: boolean;
    items: NativeShareTargetItem[];
}
