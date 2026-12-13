import { type Ref } from 'react';
import type { CameraHandle, CameraProps } from "./types.js";
export type { CameraCapturedPicture, CameraCode, CameraFrame, CameraCodeType, CameraFacing, CameraFlashMode, CameraHandle, CameraPictureOptions, CameraProps, CameraRecording, CameraState, CameraTake, } from "./types.js";
export declare function Camera<Result = unknown>({ active, facing, codeTypes, torch, zoom, fps, hdr: _hdr, stabilization: _stabilization, onStateChange, onCodeScanned, frameProcessor, frameWidth, onFrameResult, style, ref, ...attributes }: CameraProps<Result> & {
    ref?: Ref<CameraHandle>;
}): import("react").JSX.Element;
