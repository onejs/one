export declare const Linking: Readonly<{
    initialURL(): Promise<string | null>;
    open(url: string): Promise<void>;
    subscribe(listener: (url: string) => void): () => void;
}>;
