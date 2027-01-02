import { withReactNativeBarAppearance } from '@one/runtime/ios/react-native-bar-appearance'
import {
  UIKitStack,
  type StackAppearance,
  type StackChrome,
} from '@one/runtime/ios/uikit-stack'
import { createContext, forwardRef, useLayoutEffect, useState } from 'react'
import type { CoreViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'

const Stack = withReactNativeBarAppearance(UIKitStack)

// UIModalPresentationStyle and UIModalTransitionStyle as RCTModalHostView picks them
const presentations = {
  fullScreen: 'fullScreenModal',
  pageSheet: 'pageSheet',
  formSheet: 'formSheet',
  overFullScreen: 'transparentModal',
} as const
const animations = { none: 'none', slide: 'default', fade: 'fade' } as const

const chrome: StackChrome = {
  height: createContext<number | undefined>(undefined),
  shown: createContext(false),
  initialHeight: () => 0,
  resolveSheet: (_, contentHeight) => ({ detents: [1], contentHeight }),
}
const appearance: StackAppearance = {
  colors: {
    primary: 'transparent',
    card: 'transparent',
    background: 'transparent',
    text: 'transparent',
    notification: 'transparent',
  },
  fonts: { regular: { fontWeight: '400' }, bold: { fontWeight: '700' } },
  foreground: (background) => background,
}
const page = { headerShown: false, contentStyle: { backgroundColor: 'transparent' } }
const base = { name: 'presenter', key: 'presenter' }
const modal = { name: 'modal', key: 'modal' }

type Props = CoreViewProps & {
  visible?: boolean
  presentationStyle?: keyof typeof presentations
  animationType?: keyof typeof animations
  allowSwipeDismissal?: boolean
  onRequestClose?: (event: { nativeEvent: null }) => void
  onShow?: (event: { nativeEvent: null }) => void
  onDismiss?: () => void
}

// React Native's Modal: its content is a page presented over an empty one
export const NativeModal = forwardRef<PeachInstance, Props>(
  function NativeModal(props, ref) {
    const { visible = true, allowSwipeDismissal = false } = props
    // the presenter reaches the window before it presents, so the first page animates in too
    const [presented, setPresented] = useState(false)
    useLayoutEffect(() => setPresented(visible), [visible])
    const routes = presented ? [base, modal] : [base]
    return (
      <Stack
        host={ref}
        style={{ position: 'absolute', width: 0, height: 0 }}
        state={{ routes, index: routes.length - 1 }}
        descriptors={{
          presenter: {
            route: base,
            options: page,
            canGoBack: () => false,
            render: () => null,
          },
          ...(presented && {
            modal: {
              route: modal,
              options: {
                ...page,
                presentation: presentations[props.presentationStyle ?? 'fullScreen'],
                animation: animations[props.animationType ?? 'none'],
              },
              guardsRemoval: !allowSwipeDismissal,
              canGoBack: () => true,
              render: () => props.children,
            },
          }),
        }}
        appearance={appearance}
        chrome={chrome}
        dismiss={(_, completed) => {
          if (completed) setPresented(false)
          props.onRequestClose?.({ nativeEvent: null })
        }}
        onTransition={(event, key, closing) => {
          if (event !== 'transitionEnd' || key !== modal.key) return
          if (closing) props.onDismiss?.()
          else props.onShow?.({ nativeEvent: null })
        }}
      />
    )
  },
)
