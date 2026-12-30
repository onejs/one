import { createNativeView } from './view-host'
import type { ViewProps } from '../../../one-v3/src/style/nativeStyleTypes'
import type { StyleBinding } from '../value/client'
import type { BoxProps, PeachInstance } from '../web/react-client'
import type { NativeAccessibilityProps } from './accessibility'
import type { ForwardRefExoticComponent, RefAttributes } from 'react'

type NativeViewProps = ViewProps &
  Omit<NativeAccessibilityProps, keyof ViewProps> &
  Pick<
    BoxProps,
    'focusInert' | 'pressKeepsFocus' | 'hiddenDisplay' | 'nativeContainer'
  > & {
    __peachHiddenStyle?: ViewProps['style']
    styleBindings?: readonly StyleBinding[]
    leaf?: boolean
    motion?: unknown
  }

const NativeViewHost = createNativeView(() => undefined)
export const NativeView: ForwardRefExoticComponent<
  NativeViewProps & RefAttributes<PeachInstance>
> = NativeViewHost
export { NativeViewHost }
