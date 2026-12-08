import type { DataScannerRect } from "./contracts.js";
import type { DataScannerOptions, DataScannerViewControllerDelegate } from "./types.js";
export type * from "./types.js";
export declare class DataScannerViewController {
    static readonly isSupported = false;
    static readonly isAvailable = false;
    static readonly supportedTextRecognitionLanguages: string[];
    static readonly RecognizedDataType: {
        text(languages?: string[], textContentType?: import("./contracts.js").DataScannerTextContentType): import("./contracts.js").DataScannerRecognizedDataType;
        barcode(symbologies?: string[]): import("./contracts.js").DataScannerRecognizedDataType;
    };
    private readonly configuration;
    delegate: DataScannerViewControllerDelegate<DataScannerViewController> | null;
    regionOfInterest: DataScannerRect | undefined;
    constructor(options: DataScannerOptions);
    get recognizedDataTypes(): import("./contracts.js").DataScannerRecognizedDataType[];
    get qualityLevel(): import("./contracts.js").DataScannerQualityLevel;
    get recognizesMultipleItems(): boolean;
    get isHighFrameRateTrackingEnabled(): boolean;
    get isPinchToZoomEnabled(): boolean;
    get isGuidanceEnabled(): boolean;
    get isHighlightingEnabled(): boolean;
    private unavailable;
    get isScanning(): boolean;
    get minZoomFactor(): number;
    get maxZoomFactor(): number;
    get zoomFactor(): number;
    set zoomFactor(_value: number);
    get recognizedItems(): AsyncIterable<import("./types.js").RecognizedItem[]>;
    present(_animated?: boolean): Promise<void>;
    dismiss(_animated?: boolean): Promise<void>;
    startScanning(): void;
    stopScanning(): void;
    capturePhoto(): Promise<import("../vision-kit/types.js").UIImage>;
}
