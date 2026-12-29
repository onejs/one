export interface DataPackageView {
    contains(formatId: string): boolean;
    getTextAsync(): Promise<string>;
}
export declare const Clipboard: {
    getContent(): DataPackageView;
};
export declare const StandardDataFormats: {
    readonly text: string;
};
