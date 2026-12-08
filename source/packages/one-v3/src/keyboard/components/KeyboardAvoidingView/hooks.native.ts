import { useLayoutEffect } from 'react'
import { Platform } from 'react-native'
import { runOnUI, useSharedValue } from 'react-native-reanimated'
import { useKeyboardContext } from '../../context.native'
import { useKeyboardHandler } from '../../hooks/index.native'

const OS = Platform.OS

export const useKeyboardAnimation = () => {
  const { reanimated } = useKeyboardContext()

  const heightWhenOpened = useSharedValue(0)
  const height = useSharedValue(0)
  const progress = useSharedValue(0)
  const isClosed = useSharedValue(true)
  const hasReceivedEvent = useSharedValue(false)

  useLayoutEffect(() => {
    // writes from JS are applied on the UI thread asynchronously, so they may
    // overwrite values set by keyboard events that arrived in between (i. e. when
    // input has `autoFocus`) - set initial values only if no event arrived yet
    runOnUI(() => {
      'worklet'

      if (hasReceivedEvent.value) {
        return
      }

      const initialHeight = -reanimated.height.value
      const initialProgress = reanimated.progress.value

      heightWhenOpened.set(initialHeight)
      height.set(initialHeight)
      progress.set(initialProgress)
      isClosed.set(initialProgress === 0)
    })()
  }, [])

  useKeyboardHandler(
    {
      onStart: (e) => {
        'worklet'

        hasReceivedEvent.set(true)

        if (e.height > 0) {
          isClosed.set(false)
          heightWhenOpened.set(e.height)
        }
      },
      onMove: (e) => {
        'worklet'

        hasReceivedEvent.set(true)
        progress.set(e.progress)
        height.set(e.height)
      },
      onInteractive: (e) => {
        'worklet'

        hasReceivedEvent.set(true)
        progress.set(e.progress)
        height.set(e.height)
      },
      onEnd: (e) => {
        'worklet'

        hasReceivedEvent.set(true)
        isClosed.set(e.height === 0)

        // `onStart` may have been dispatched before this handler was attached
        if (e.height > 0 && e.progress === 1) {
          heightWhenOpened.set(e.height)
        }

        height.set(e.height)
        progress.set(e.progress)
      },
    },
    [],
  )

  return { height, progress, heightWhenOpened, isClosed }
}
export const useTranslateAnimation = () => {
  const { reanimated } = useKeyboardContext()

  const padding = useSharedValue(0)
  const translate = useSharedValue(0)
  const hasReceivedEvent = useSharedValue(false)

  useLayoutEffect(() => {
    // see `useKeyboardAnimation` for an explanation
    runOnUI(() => {
      'worklet'

      if (!hasReceivedEvent.value) {
        padding.set(reanimated.progress.value)
      }
    })()
  }, [])

  useKeyboardHandler(
    {
      onStart: (e) => {
        'worklet'

        hasReceivedEvent.set(true)

        if (e.height === 0) {
          padding.set(0)
        }
        if (OS === 'ios') {
          translate.set(e.progress)
        }
      },
      onMove: (e) => {
        'worklet'

        hasReceivedEvent.set(true)

        if (OS !== 'ios') {
          translate.set(e.progress)
        }
      },
      onInteractive: (e) => {
        'worklet'

        hasReceivedEvent.set(true)
        padding.set(0)

        translate.set(e.progress)
      },
      onEnd: (e) => {
        'worklet'

        hasReceivedEvent.set(true)
        padding.set(e.progress)

        if (OS !== 'ios') {
          translate.set(e.progress)
        }
      },
    },
    [],
  )

  return { translate, padding }
}
