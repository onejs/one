import type { StorageFile } from "./Windows.Storage.js";
export declare class FileOpenPicker {
    #private;
    readonly fileTypeFilter: {
        append: (value: string) => void;
    };
    pickSingleFileAsync(): Promise<StorageFile | null>;
}
