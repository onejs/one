import {
  interpolate,
  platformValue,
  PlatformValue,
  type Value,
} from '@one/runtime/value/client'
import { useSharedSource } from '@one/runtime/value/reanimated-source'
import { CoreContext } from '@one/runtime/web/react-client'
/* eslint react/jsx-sort-props: off */
import React, {
  useCallback,
  useContext,
  useEffect,
  useMemo,
  useRef,
  useState,
} from 'react'
import { Animated, StyleSheet } from 'react-native'
import { controlEdgeToEdgeValues, isEdgeToEdge } from 'react-native-is-edge-to-edge'
import { useSharedValue } from 'react-native-reanimated'
import {
  FocusedInputEvents,
  KeyboardControllerView,
  KeyboardControllerViewCommands,
} from './bindings.native'
import { KeyboardContext } from './context.native'
import { useAnimatedValue, useEventHandlerRegistration } from './internal.native'
import { KeyboardController } from './module'
import { useFocusedInputLayoutHandler } from './reanimated.native'
import type { KeyboardAnimationContext } from './context.native'
import type {
  FocusedInputLayoutChangedEvent,
  KeyboardProviderProps,
} from './typings/index'
import type { ViewStyle } from 'react-native'

function followSource(target: unknown, source: Value<number>) {
  if (!isFollowable(target)) throw new Error('followSource needs an Animated.Value')
  target.follow(source)
}

function isFollowable(
  target: unknown,
): target is Animated.Value & { follow(source: Value<number>): void } {
  return (
    target instanceof Animated.Value &&
    'follow' in target &&
    typeof target.follow === 'function'
  )
}

const IS_EDGE_TO_EDGE = isEdgeToEdge()

type Styles = {
  container: ViewStyle
}

const styles = StyleSheet.create<Styles>({
  container: {
    flex: 1,
  },
})

/**
 * A component that wrap your app. Under the hood it works with {@link https://kirillzyusko.github.io/react-native-keyboard-controller/docs/api/keyboard-controller-view|KeyboardControllerView} to receive events during keyboard movements,
 * maps these events to `Animated`/`Reanimated` values and store them in context.
 *
 * @param props - Provider props, such as `statusBarTranslucent`, `navigationBarTranslucent`, etc.
 * @returns A component that should be mounted in root of your App layout.
 * @see {@link https://kirillzyusko.github.io/react-native-keyboard-controller/docs/api/keyboard-provider|Documentation} page for more details.
 * @example
 * ```tsx
 * <KeyboardProvider>
 *   <NavigationContainer />
 * </KeyboardProvider>
 * ```
 */
export const KeyboardProvider = (props: KeyboardProviderProps) => {
  const {
    children,
    statusBarTranslucent,
    navigationBarTranslucent,
    preserveEdgeToEdge,
    enabled: initiallyEnabled = true,
    preload = true,
  } = props
  // ref
  const viewRef = useRef<React.ComponentRef<typeof KeyboardControllerView>>(null)
  // state
  const [enabled, setEnabled] = useState(initiallyEnabled)
  // animated values
  const progress = useAnimatedValue(0)
  const height = useAnimatedValue(0)
  // shared values
  const core = useContext(CoreContext)
  if (!core) throw new Error('KeyboardProvider requires a One root')
  const sources = useMemo(() => {
    const keyboard = platformValue(core, PlatformValue.keyboardHeight)
    const progress = platformValue(core, PlatformValue.keyboardProgress)
    return { keyboard, progress, height: interpolate(keyboard, [0, 1], [0, -1]) }
  }, [core])
  useMemo(() => {
    followSource(progress, sources.progress)
    followSource(height, sources.keyboard)
  }, [progress, height, sources])
  const progressSV = useSharedSource(sources.progress)
  const heightSV = useSharedSource(sources.height)
  const layout = useSharedValue<FocusedInputLayoutChangedEvent | null>(null)
  const setKeyboardHandlers = useEventHandlerRegistration(viewRef)
  const setInputHandlers = useEventHandlerRegistration(viewRef)
  const update = useCallback(async () => {
    const view = viewRef.current
    if (!view) return
    KeyboardControllerViewCommands.synchronizeFocusedInputLayout(view)

    await new Promise((resolve) => {
      const subscription = FocusedInputEvents.addListener('layoutDidSynchronize', () => {
        subscription.remove()
        resolve(null)
      })
    })
  }, [])
  // memo
  const context = useMemo<KeyboardAnimationContext>(
    () => ({
      enabled,
      animated: { progress: progress, height: Animated.multiply(height, -1) },
      reanimated: { progress: progressSV, height: heightSV },
      layout,
      update,
      setKeyboardHandlers,
      setInputHandlers,
      setEnabled,
    }),
    [
      enabled,
      progress,
      height,
      progressSV,
      heightSV,
      layout,
      update,
      setKeyboardHandlers,
      setInputHandlers,
    ],
  )
  const inputLayoutHandler = useFocusedInputLayoutHandler(
    {
      onFocusedInputLayoutChanged: (e) => {
        'worklet'

        if (e.target !== -1) {
          layout.set(e)
        } else {
          layout.set(null)
        }
      },
    },
    [],
  )

  useEffect(() => {
    const detachInputLayoutHandler = setInputHandlers(inputLayoutHandler)

    return () => {
      detachInputLayoutHandler()
    }
  }, [inputLayoutHandler, setInputHandlers])

  useEffect(() => {
    if (preload) {
      KeyboardController.preload()
    }
  }, [preload])

  if (__DEV__) {
    controlEdgeToEdgeValues({
      statusBarTranslucent,
      navigationBarTranslucent,
      preserveEdgeToEdge,
    })
  }

  return (
    <KeyboardContext.Provider value={context}>
      <KeyboardControllerView
        ref={viewRef}
        enabled={enabled}
        navigationBarTranslucent={IS_EDGE_TO_EDGE || navigationBarTranslucent}
        statusBarTranslucent={IS_EDGE_TO_EDGE || statusBarTranslucent}
        preserveEdgeToEdge={IS_EDGE_TO_EDGE || preserveEdgeToEdge}
        style={styles.container}
      >
        {children}
      </KeyboardControllerView>
    </KeyboardContext.Provider>
  )
}
