import type { SDKHandleFields } from '../sdk/handle'
import type {
  OneSDKDispatch as Dispatch,
  OneSDKPoint as Point,
  OneSDKRect as Rect,
  OneSDKResult as Result,
} from '../sdk/wireContract'
import type { AnyMap } from 'react-native-nitro-modules/lib/typescript/AnyMap'
import type { HybridObject } from 'react-native-nitro-modules/lib/typescript/HybridObject'
import type { Sync } from 'react-native-nitro-modules/lib/typescript/Sync'

export interface OneSDKHandle extends HybridObject<{ ios: 'swift' }>, SDKHandleFields {}
interface OneSDKRect extends Rect {}
interface OneSDKPoint extends Point {}
export interface OneSDKResult extends Result<OneSDKHandle, AnyMap> {}

// nitrogen uses this declaration order to lay out the native variant.
type OneSDKValue =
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

// native code calls back into javascript through one dispatcher per call:
// `index` is the {"$f": index} the arguments named
export type OneSDKSyncDispatch = Sync<
  (
    index: number,
    data: AnyMap,
    handles: OneSDKHandle[],
    buffers: ArrayBuffer[],
  ) => OneSDKResult
>

type OneSDKDispatch = Dispatch<OneSDKHandle, AnyMap>

// the one native surface every generated sdk binding calls. `id` numbers a
// symbol in the module's generated table; direct calls pass primitives,
// buffers, dates, structs and handles as Nitro values, and container or
// callback calls pass a OneSDKResult envelope.
export interface OneSDK extends HybridObject<{ ios: 'swift' }> {
  // the generated table observes a property by key-value observing or observation tracking
  observe(
    module: string,
    id: number,
    data: AnyMap,
    handles: OneSDKHandle[],
    listener: (result: OneSDKResult) => void,
  ): () => void
  // follows a handle holding a Combine publisher or an AsyncSequence
  subscribe(handle: OneSDKHandle, listener: (result: OneSDKResult) => void): () => void
  call(
    module: string,
    id: number,
    receiver: OneSDKValue,
    arg0: OneSDKValue,
    arg1: OneSDKValue,
    dispatch?: OneSDKDispatch,
  ): OneSDKValue
  callSync(
    module: string,
    id: number,
    data: OneSDKResult,
    dispatch: OneSDKDispatch,
    syncDispatch: OneSDKSyncDispatch,
  ): OneSDKValue
  callFunction(
    handle: OneSDKHandle,
    arg0: OneSDKValue,
    arg1: OneSDKValue,
    dispatch?: OneSDKDispatch,
  ): Promise<OneSDKValue>
  callAsync(
    module: string,
    id: number,
    receiver: OneSDKValue,
    arg0: OneSDKValue,
    arg1: OneSDKValue,
    dispatch?: OneSDKDispatch,
  ): Promise<OneSDKValue>
}
