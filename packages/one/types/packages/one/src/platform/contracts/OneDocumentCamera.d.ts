import type { NativeObject } from "./nativeObject.js";
export interface DocumentCameraError {
    domain: string;
    code: number;
    localizedDescription: string;
}
export interface DocumentCameraImageSize {
    width: number;
    height: number;
}
export interface DocumentCameraImageFields {
    readonly size: DocumentCameraImageSize;
    readonly scale: number;
    pngData(): ArrayBuffer | undefined;
    jpegData(compressionQuality: number): ArrayBuffer | undefined;
}
export interface DocumentCameraImage extends DocumentCameraImageFields, NativeObject {
}
export interface DocumentCameraScanFields {
    readonly title: string;
    readonly pageCount: number;
}
export interface DocumentCameraScan extends DocumentCameraScanFields, NativeObject {
    imageOfPage(at: number): DocumentCameraImage;
}
