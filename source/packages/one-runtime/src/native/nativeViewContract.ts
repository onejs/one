import type { ComponentType, ReactNode, Ref } from 'react'

export type NativeProps<P extends object> = {
  component: ComponentType<P>
  props: P
  style?: unknown
  ref?: Ref<unknown>
}
export type NativeViewHost = <P extends object>(props: NativeProps<P>) => ReactNode

export type NativeSplitColumn = 'sidebar' | 'content' | 'detail'
export type NativeColumnScroll = { offset: number; range: number }
export type ObserveNativeColumnScroll = (
  column: NativeSplitColumn,
  listener: (scroll: NativeColumnScroll | null) => void,
) => (() => void) | undefined
