import type { OneSDKHandle } from './handle'

export interface OneSDKPoint {
  x: number
  y: number
}

export interface OneSDKRect {
  x: number
  y: number
  width: number
  height: number
}

type SDKDataValue = null | boolean | number | bigint | string | SDKDataValue[] | SDKData
export type SDKData = { [key: string]: SDKDataValue }

export interface OneSDKResult<Handle = OneSDKHandle, Data = SDKData> {
  data: Data
  handles: Handle[]
  buffers?: ArrayBuffer[]
}

export type OneSDKValue =
  | null
  | boolean
  | number
  | string
  | ArrayBuffer
  | Date
  | OneSDKHandle
  | OneSDKRect
  | OneSDKPoint
  | OneSDKResult

// native callbacks identify the JS callback by its index in the call envelope
export type OneSDKDispatch<Handle = OneSDKHandle, Data = SDKData> = (
  index: number,
  data: Data,
  handles: Handle[],
  buffers: ArrayBuffer[],
) => void

export interface SDKNative {
  observe(
    module: string,
    id: number,
    data: SDKData,
    handles: OneSDKHandle[],
    listener: (result: OneSDKResult) => void,
  ): () => void
  subscribe(handle: OneSDKHandle, listener: (result: OneSDKResult) => void): () => void
  call(
    module: string,
    id: number,
    receiver?: OneSDKValue,
    arg0?: OneSDKValue,
    arg1?: OneSDKValue,
    dispatch?: OneSDKDispatch,
  ): OneSDKValue
  callSync(
    module: string,
    id: number,
    data: OneSDKResult,
    dispatch: OneSDKDispatch,
    syncDispatch: (
      index: number,
      data: SDKData,
      handles: OneSDKHandle[],
      buffers: ArrayBuffer[],
    ) => OneSDKResult,
  ): OneSDKValue
  callAsync(
    module: string,
    id: number,
    receiver?: OneSDKValue,
    arg0?: OneSDKValue,
    arg1?: OneSDKValue,
    dispatch?: OneSDKDispatch,
  ): Promise<OneSDKValue>
  callFunction(
    handle: OneSDKHandle,
    arg0?: OneSDKValue,
    arg1?: OneSDKValue,
    dispatch?: OneSDKDispatch,
  ): Promise<OneSDKValue>
}
