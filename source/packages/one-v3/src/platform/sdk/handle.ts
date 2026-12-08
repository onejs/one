import type { NativeObject } from '../contracts/nativeObject'

// a native value lives until javascript drops its handle
export interface SDKHandleFields {
  readonly typeName: string
  readonly identity?: string
  readonly superclasses?: string[]
  readonly callable?: boolean
}

export interface OneSDKHandle extends SDKHandleFields, NativeObject {}

// type-only: generated classes list the properties react can observe
export interface SDKHandle {
  readonly $observable: {}
}
export class SDKHandle {
  constructor(
    readonly $handle: OneSDKHandle,
    readonly $identity: string | OneSDKHandle = $handle,
  ) {}
}

export type SDKSequence<T> = SDKHandle & { readonly $element: T }
