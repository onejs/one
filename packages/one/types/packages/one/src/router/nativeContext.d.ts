
export interface NativeApplicationContext {
    serverURL: string;
}
export declare function setNativeApplicationContext({ serverURL }: NativeApplicationContext): () => void;
export declare function getURL(): string;
