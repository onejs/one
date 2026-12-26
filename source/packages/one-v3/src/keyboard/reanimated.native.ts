import {
  useEvent,
  useAnimatedProps as useReanimatedAnimatedProps,
  useAnimatedReaction as useReanimatedAnimatedReaction,
  useAnimatedStyle as useReanimatedAnimatedStyle,
  useDerivedValue as useReanimatedDerivedValue,
  useHandler as useReanimatedHandler,
} from 'react-native-reanimated'
import type {
  EventWithName,
  FocusedInputLayoutChangedEvent,
  FocusedInputLayoutHandlerHook,
} from './typings/index'

type EventContext = Record<string, unknown>

// Dependencies are only needed on Web when the Babel plugin is unavailable.
export const useAnimatedProps: typeof useReanimatedAnimatedProps = (
  updater,
  _dependencies,
  adapters,
  isAnimatedProps,
) => useReanimatedAnimatedProps(updater, undefined, adapters, isAnimatedProps)
export const useAnimatedReaction: typeof useReanimatedAnimatedReaction = (
  prepare,
  react,
) => useReanimatedAnimatedReaction(prepare, react)
export const useAnimatedStyle: typeof useReanimatedAnimatedStyle = (updater) =>
  useReanimatedAnimatedStyle(updater)
export const useDerivedValue: typeof useReanimatedDerivedValue = (updater) =>
  useReanimatedDerivedValue(updater)
export const useHandler: typeof useReanimatedHandler = (handlers) =>
  useReanimatedHandler(handlers)

export const useFocusedInputLayoutHandler: FocusedInputLayoutHandlerHook<
  EventContext,
  EventWithName<FocusedInputLayoutChangedEvent>
> = (handlers, dependencies) => {
  const { context, doDependenciesDiffer } = useHandler(handlers, dependencies)

  return useEvent(
    (event) => {
      'worklet'
      const { onFocusedInputLayoutChanged } = handlers

      if (
        onFocusedInputLayoutChanged &&
        event.eventName.endsWith('onFocusedInputLayoutChanged')
      ) {
        onFocusedInputLayoutChanged(event, context)
      }
    },
    ['onFocusedInputLayoutChanged'],
    doDependenciesDiffer,
  )
}
