import { createNativeView } from '@one/runtime/native/view-host'
import { useAndroidViewFeedback } from './android-view-feedback'
import { useNativeResponder } from './gesture-responder'
import type {
  StyleProp,
  ViewStyle as OneViewStyle,
} from '../../../one-v3/src/style/nativeStyleTypes'
import type { CoreViewProps } from './View'
import type { NativeAccessibilityProps } from '@one/runtime/native/accessibility'
import type { StyleBinding } from '@one/runtime/value/client'
import type { BoxProps } from '@one/runtime/web/react-client'
import type { ViewProps as RNViewProps, ViewStyle as RNViewStyle } from 'react-native'

type NativeViewProps = Omit<CoreViewProps, 'style'> &
  Omit<RNViewProps, keyof CoreViewProps | 'style' | keyof NativeAccessibilityProps> &
  Omit<NativeAccessibilityProps, keyof CoreViewProps> &
  Pick<BoxProps, 'focusInert' | 'hiddenDisplay' | 'nativeContainer'> & {
    style?: StyleProp<OneViewStyle | Readonly<Partial<RNViewStyle>>>
    styleBindings?: readonly StyleBinding[]
    leaf?: boolean
    focusable?: boolean
    motion?: unknown
    nativeBackgroundAndroid?: unknown
    nativeForegroundAndroid?: unknown
    collapsable?: boolean
  }

export const NativeView = createNativeView<NativeViewProps>((props, instance) => {
  const responder = useNativeResponder(props, instance)
  useAndroidViewFeedback(
    instance,
    props.nativeBackgroundAndroid,
    props.nativeForegroundAndroid,
  )
  return responder
})

export { NativeView as NativeViewHost }
