import React, {
  forwardRef,
  useCallback,
  useEffect,
  useImperativeHandle,
  useMemo,
} from 'react'
import Reanimated, {
  clamp,
  interpolate,
  runOnUI,
  scrollTo,
  useAnimatedRef,
  useSharedValue,
} from 'react-native-reanimated'
import {
  useFocusedInputHandler,
  useReanimatedFocusedInput,
  useWindowDimensions,
} from '../../hooks/index.native'
import {
  useAnimatedReaction,
  useAnimatedStyle,
  useDerivedValue,
} from '../../reanimated.native'
import { findNodeHandle } from '../../utils/findNodeHandle/index.native'
import useCombinedRef from '../hooks/useCombinedRef'
import useScrollState from '../hooks/useScrollState.native'
import ScrollViewWithBottomPadding from '../ScrollViewWithBottomPadding/index.native'
import { useSmoothKeyboardHandler } from './useSmoothKeyboardHandler.native'
import { scrollDistanceWithRespectToSnapPoints } from './utils'
import type {
  FocusedInputLayoutChangedEvent,
  FocusedInputSelectionChangedEvent,
  NativeEvent,
} from '../../typings/index'
import type {
  KeyboardAwareScrollViewProps,
  KeyboardAwareScrollViewRef,
} from './types.native'
import type { LayoutChangeEvent, ScrollView } from 'react-native'

// Everything begins from `onStart` handler. This handler is called every time,
// when keyboard changes its size or when focused `TextInput` was changed. In
// this handler we are calculating/memoizing values which later will be used
// during layout movement. For that we calculate:
// - layout of focused field (`layout`) - to understand whether there will be overlap
// - initial keyboard size (`initialKeyboardSize`) - used in scroll interpolation
// - future keyboard height (`keyboardHeight`) - used in scroll interpolation
// - current scroll position (`scrollPosition`) - used to scroll from this point
//
// Once we've calculated all necessary variables - we can actually start to use them.
// It happens in `onMove` handler - this function simply calls `maybeScroll` with
// current keyboard frame height. This functions makes the smooth transition.
//
// When the transition has finished we go to `onEnd` handler. In this handler
// we verify, that the current field is not overlapped within a keyboard frame.
// For full `onStart`/`onMove`/`onEnd` flow it may look like a redundant thing,
// however there could be some cases, when `onMove` is not called:
// - on iOS when TextInput was changed - keyboard transition is instant
// - on Android when TextInput was changed and keyboard size wasn't changed
// So `onEnd` handler handle the case, when `onMove` wasn't triggered.
//
// ====================================================================================================================+
// -----------------------------------------------------Flow chart-----------------------------------------------------+
// ====================================================================================================================+
//
// +============================+       +============================+        +==================================+
// +  User Press on TextInput   +   =>  +  Keyboard starts showing   +   =>   + As keyboard moves frame by frame +  =>
// +                            +       +       (run `onStart`)      +        +    `onMove` is getting called    +
// +============================+       +============================+        +==================================+
//
// +============================+       +============================+        +=====================================+
// + Keyboard is shown and we   +   =>  +    User moved focus to     +   =>   + Only `onStart`/`onEnd` maybe called +
// +    call `onEnd` handler    +       +     another `TextInput`    +        +    (without involving `onMove`)     +
// +============================+       +============================+        +=====================================+
//

/**
 * A ScrollView component that automatically handles keyboard appearance and disappearance
 * by adjusting its content position to ensure the focused input remains visible.
 *
 * The component uses a sophisticated animation system to smoothly handle keyboard transitions
 * and maintain proper scroll position during keyboard interactions.
 *
 * @returns A ScrollView component that handles keyboard interactions.
 * @see {@link https://kirillzyusko.github.io/react-native-keyboard-controller/docs/api/components/keyboard-aware-scroll-view|Documentation} page for more details.
 * @example
 * ```tsx
 * <KeyboardAwareScrollView bottomOffset={20}>
 *   <TextInput placeholder="Enter text" />
 *   <TextInput placeholder="Another input" />
 * </KeyboardAwareScrollView>
 * ```
 */
const KeyboardAwareScrollView = forwardRef<
  KeyboardAwareScrollViewRef,
  React.PropsWithChildren<KeyboardAwareScrollViewProps>
>(
  (
    {
      children,
      onLayout,
      bottomOffset = 0,
      disableScrollOnKeyboardHide = false,
      enabled = true,
      extraKeyboardSpace = 0,
      mode = 'insets',
      ScrollViewComponent = Reanimated.ScrollView,
      snapToOffsets,
      ...rest
    },
    ref,
  ) => {
    const scrollViewAnimatedRef = useAnimatedRef<Reanimated.ScrollView>()
    const scrollViewRef = React.useRef<React.ComponentRef<typeof ScrollView>>(null)
    const onRef = useCombinedRef(scrollViewAnimatedRef, scrollViewRef)
    const scrollViewTarget = useSharedValue<number | null>(null)
    const scrollPosition = useSharedValue(0)
    const {
      offset: position,
      layout: scrollViewLayout,
      size: scrollViewContentSize,
    } = useScrollState(scrollViewAnimatedRef)
    const currentKeyboardFrameHeight = useSharedValue(0)
    const keyboardHeight = useSharedValue(0)
    const keyboardWillAppear = useSharedValue(false)
    const keyboardWillHide = useSharedValue(false)
    const tag = useSharedValue(-1)
    const initialKeyboardSize = useSharedValue(0)
    const scrollBeforeKeyboardMovement = useSharedValue(0)
    const { input, update } = useReanimatedFocusedInput()
    const layout = useSharedValue<FocusedInputLayoutChangedEvent | null>(null)
    const lastSelection = useSharedValue<FocusedInputSelectionChangedEvent | null>(null)
    const ghostViewSpace = useSharedValue(-1)
    const pendingSelectionForFocus = useSharedValue(false)
    const selectionUpdatedSinceHide = useSharedValue(false)
    const lastSelectionChangeTime = useSharedValue(0)

    const { height } = useWindowDimensions()

    const syncScrollViewTarget = useCallback(() => {
      scrollViewTarget.set(findNodeHandle(scrollViewAnimatedRef.current) ?? null)
    }, [scrollViewAnimatedRef, scrollViewTarget])
    const onScrollViewLayout = useCallback(
      (e: LayoutChangeEvent) => {
        syncScrollViewTarget()
        onLayout?.(e)
      },
      [onLayout, syncScrollViewTarget],
    )

    useEffect(() => {
      syncScrollViewTarget()
    }, [syncScrollViewTarget])

    /**
     * Function that will scroll a ScrollView as keyboard gets moving.
     */
    const maybeScroll = useCallback(
      (e: number, animated: boolean = false) => {
        'worklet'

        if (!enabled) {
          return 0
        }

        // input belongs to ScrollView
        if (layout.value?.parentScrollViewTarget !== scrollViewTarget.value) {
          return 0
        }

        const visibleRect = height - keyboardHeight.value
        const absoluteY = layout.value?.layout.absoluteY || 0
        const inputHeight = layout.value?.layout.height || 0
        const point = absoluteY + inputHeight

        if (visibleRect - point <= bottomOffset) {
          const relativeScrollTo = keyboardHeight.value - (height - point) + bottomOffset
          const interpolatedScrollTo = interpolate(
            e,
            [initialKeyboardSize.value, keyboardHeight.value],
            [
              0,
              scrollDistanceWithRespectToSnapPoints(
                relativeScrollTo + scrollPosition.value,
                snapToOffsets,
              ) - scrollPosition.value,
            ],
          )
          const targetScrollY = Math.max(interpolatedScrollTo, 0) + scrollPosition.value

          scrollTo(scrollViewAnimatedRef, 0, targetScrollY, animated)

          return interpolatedScrollTo
        }

        const contentY = layout.value?.layout.contentY || 0

        if (contentY + inputHeight < scrollPosition.value) {
          const positionOnScreen = visibleRect - bottomOffset
          const topOfScreen = scrollPosition.value + point

          scrollTo(scrollViewAnimatedRef, 0, topOfScreen - positionOnScreen, animated)
        }

        return 0
      },
      [
        bottomOffset,
        enabled,
        height,
        snapToOffsets,
        layout,
        scrollViewTarget,
        keyboardHeight,
        initialKeyboardSize,
        scrollPosition,
        scrollViewAnimatedRef,
      ],
    )
    const removeGhostPadding = useCallback(
      (e: number) => {
        'worklet'

        // layout mode: the spacer view participates in layout, so the ScrollView
        // reflows naturally when it shrinks — no manual scroll correction needed.
        if (mode === 'layout') {
          return false
        }

        // insets mode: `ScrollViewWithBottomPadding` extends scrollable area without
        // changing layout, so when the keyboard hides and we're at the end of the
        // ScrollView we must manually scroll back.
        if (
          enabled &&
          keyboardWillHide.value &&
          keyboardHeight.value > 0 &&
          ghostViewSpace.value > 0
        ) {
          scrollTo(
            scrollViewAnimatedRef,
            0,
            scrollPosition.value -
              interpolate(
                e,
                [initialKeyboardSize.value, keyboardHeight.value],
                [ghostViewSpace.value, 0],
              ),
            false,
          )

          return true
        }

        return false
      },
      [
        enabled,
        mode,
        keyboardWillHide,
        keyboardHeight,
        ghostViewSpace,
        scrollViewAnimatedRef,
        scrollPosition,
        initialKeyboardSize,
      ],
    )
    const performScrollWithPositionRestoration = useCallback(
      (newPosition: number) => {
        'worklet'

        const prevScroll = scrollPosition.value

        scrollPosition.set(newPosition)
        maybeScroll(keyboardHeight.value, true)
        scrollPosition.set(prevScroll)
      },
      [scrollPosition, keyboardHeight, maybeScroll],
    )
    const syncKeyboardFrame = useCallback(
      (e: NativeEvent) => {
        'worklet'

        const keyboardFrame = interpolate(
          e.height,
          [0, keyboardHeight.value],
          [0, keyboardHeight.value + extraKeyboardSpace],
        )

        currentKeyboardFrameHeight.set(keyboardFrame)
      },
      [extraKeyboardSpace, keyboardHeight, currentKeyboardFrameHeight],
    )

    const updateLayoutFromSelection = useCallback(() => {
      'worklet'

      const customHeight = lastSelection.value?.selection.end.y

      if (!input.value?.layout || customHeight === undefined) {
        return false
      }

      layout.set({
        ...input.value,
        layout: {
          ...input.value.layout,
          // when we have multiline input with limited amount of lines, then custom height can be very big
          // so we clamp it to max input height
          height: clamp(customHeight, 0, input.value.layout.height),
        },
      })

      return true
    }, [input, lastSelection, layout])
    const scrollFromCurrentPosition = useCallback(() => {
      'worklet'

      const prevLayout = layout.value

      if (!updateLayoutFromSelection()) {
        return
      }

      performScrollWithPositionRestoration(position.value)

      layout.set(prevLayout)
    }, [
      layout,
      updateLayoutFromSelection,
      performScrollWithPositionRestoration,
      position,
    ])
    const onSelectionChange = useCallback(
      (e: FocusedInputSelectionChangedEvent) => {
        'worklet'

        const lastTarget = lastSelection.value?.target
        const latestSelection = lastSelection.value?.selection

        lastSelection.set(e)
        selectionUpdatedSinceHide.set(true)

        if (e.target !== lastTarget || pendingSelectionForFocus.value) {
          if (pendingSelectionForFocus.value) {
            // selection arrived after onStart - complete the deferred setup
            pendingSelectionForFocus.set(false)
            updateLayoutFromSelection()

            // if keyboard was already visible (focus change, no onMove expected),
            // perform the deferred scroll now
            if (!keyboardWillAppear.value && keyboardHeight.value > 0) {
              position.set(position.value + maybeScroll(keyboardHeight.value, true))
            }
          }

          return
        }
        // caret in the end + end coordinates has been changed -> we moved to a new line
        // so input may grow
        if (
          e.selection.end.position === e.selection.start.position &&
          latestSelection?.end.y !== e.selection.end.y
        ) {
          return scrollFromCurrentPosition()
        }
        // selection has been changed
        if (e.selection.start.position !== e.selection.end.position) {
          return scrollFromCurrentPosition()
        }

        const now = Date.now()
        const elapsed = now - lastSelectionChangeTime.value
        lastSelectionChangeTime.set(now)
        if (elapsed >= 200) scrollFromCurrentPosition()
      },
      [
        scrollFromCurrentPosition,
        lastSelectionChangeTime,
        updateLayoutFromSelection,
        maybeScroll,
        lastSelection,
        selectionUpdatedSinceHide,
        pendingSelectionForFocus,
        keyboardWillAppear,
        keyboardHeight,
        position,
      ],
    )

    useFocusedInputHandler(
      {
        onSelectionChange: onSelectionChange,
      },
      [onSelectionChange],
    )

    const keyboardHandlers = useMemo<Parameters<typeof useSmoothKeyboardHandler>[0]>(
      () => ({
        onStart: (e) => {
          'worklet'

          const keyboardWillChangeSize = keyboardHeight.value !== e.height && e.height > 0
          const hideWasInterrupted = keyboardWillHide.value && e.height > 0

          keyboardWillAppear.set(e.height > 0 && keyboardHeight.value === 0)
          keyboardWillHide.set(e.height === 0)

          const focusWasChanged =
            (tag.value !== e.target && e.target !== -1) || keyboardWillChangeSize

          if (keyboardWillChangeSize) {
            initialKeyboardSize.set(keyboardHeight.value)
          }

          if (keyboardWillHide.value) {
            // on back transition need to interpolate as [0, keyboardHeight]
            initialKeyboardSize.set(0)
            scrollPosition.set(scrollBeforeKeyboardMovement.value)
            pendingSelectionForFocus.set(false)
          }

          if (keyboardWillAppear.value || keyboardWillChangeSize || focusWasChanged) {
            // persist scroll value
            scrollPosition.set(position.value)
            // just persist height - later will be used in interpolation
            keyboardHeight.set(e.height)

            // insets mode: set the full contentInset upfront so that maybeScroll
            // calculations are correct from the very first onMove frame.
            // layout mode: do NOT set it here — the spacer must grow frame-by-frame
            // in onMove to avoid a premature full-height jump before the keyboard moves.
            if (mode === 'insets') {
              syncKeyboardFrame(e)
            }
          }

          // focus was changed
          if (focusWasChanged) {
            tag.set(e.target)

            if (
              lastSelection.value?.target === e.target &&
              selectionUpdatedSinceHide.value
            ) {
              // fresh selection arrived before onStart - use it to update layout
              updateLayoutFromSelection()
              pendingSelectionForFocus.set(false)
            } else {
              // selection hasn't arrived yet for the new target (iOS 15),
              // or it's stale from previous session (Android refocus same input).
              // Use stale selection as best-effort fallback if available for same target,
              // otherwise fall back to full input layout.
              // Will be corrected if a fresh onSelectionChange arrives.
              if (lastSelection.value?.target === e.target) {
                updateLayoutFromSelection()
              } else if (input.value) {
                layout.set(input.value)
              }
              pendingSelectionForFocus.set(true)
            }

            // save current scroll position - when keyboard will hide we'll reuse
            // this value to achieve smooth hide effect
            scrollBeforeKeyboardMovement.set(position.value)
          }

          if (focusWasChanged && !keyboardWillAppear.value) {
            if (!pendingSelectionForFocus.value) {
              // update position on scroll value, so `onEnd` handler
              // will pick up correct values
              position.set(position.value + maybeScroll(e.height, true))
            }
          }

          if (mode === 'insets') {
            // content shorter than the ScrollView has no ghost space: removing it would
            // target an offset above the top, which is clamped to 0 natively and makes
            // the content jump by the header inset
            ghostViewSpace.set(
              position.value -
                Math.max(
                  scrollViewContentSize.value.height - scrollViewLayout.value.height,
                  0,
                ),
            )

            if (ghostViewSpace.value > 0) {
              scrollPosition.set(position.value)
            }
          }

          if (hideWasInterrupted && !focusWasChanged) {
            // The unchanged input keeps its pre-animation layout, so its scroll
            // base must also come from before keyboard movement.
            scrollPosition.set(scrollBeforeKeyboardMovement.value)
          }
        },
        onMove: (e) => {
          'worklet'

          if (
            pendingSelectionForFocus.value &&
            lastSelection.value?.target !== tag.value
          ) {
            return
          }

          if (removeGhostPadding(e.height)) {
            return
          }

          // layout mode: drive the spacer view animation frame-by-frame
          if (mode === 'layout') {
            syncKeyboardFrame(e)
          }

          // if the user has set disableScrollOnKeyboardHide, only auto-scroll when the keyboard opens
          if (!disableScrollOnKeyboardHide || keyboardWillAppear.value) {
            maybeScroll(e.height)
          }
        },
        onEnd: (e) => {
          'worklet'

          if (e.height === 0) {
            removeGhostPadding(e.height)
          }

          keyboardHeight.set(e.height)
          scrollPosition.set(position.value)

          if (e.height === 0) {
            selectionUpdatedSinceHide.set(false)
          } else if (keyboardWillAppear.value) {
            // keyboard fully shown after appearing from hidden state — clear
            // pending flag to prevent leaking into next focus-change session.
            // Only when the keyboard was actually appearing (not a focus switch
            // with same keyboard height), otherwise we'd clear the flag before
            // onSelectionChange has a chance to process it.
            pendingSelectionForFocus.set(false)
          }

          syncKeyboardFrame(e)
        },
      }),
      [
        mode,
        maybeScroll,
        removeGhostPadding,
        disableScrollOnKeyboardHide,
        syncKeyboardFrame,
        keyboardHeight,
        keyboardWillAppear,
        keyboardWillHide,
        tag,
        initialKeyboardSize,
        scrollPosition,
        scrollBeforeKeyboardMovement,
        pendingSelectionForFocus,
        position,
        lastSelection,
        selectionUpdatedSinceHide,
        updateLayoutFromSelection,
        input,
        layout,
        ghostViewSpace,
        scrollViewContentSize,
        scrollViewLayout,
      ],
    )
    useSmoothKeyboardHandler(keyboardHandlers, [keyboardHandlers])

    const synchronize = useCallback(async () => {
      await update()

      requestAnimationFrame(() => {
        runOnUI(() => {
          'worklet'

          scrollFromCurrentPosition()
        })()
      })
    }, [update, scrollFromCurrentPosition])

    useImperativeHandle<
      KeyboardAwareScrollViewRef | null,
      KeyboardAwareScrollViewRef | null
    >(ref, () => {
      const implementation = scrollViewRef.current
      return (
        implementation &&
        Object.assign(implementation, { assureFocusedInputVisible: synchronize })
      )
    }, [synchronize])

    useEffect(() => {
      synchronize()
    }, [bottomOffset, synchronize])

    useAnimatedReaction(
      () => input.value,
      (current, previous) => {
        if (
          current?.target === previous?.target &&
          current?.layout.height !== previous?.layout.height
        ) {
          // input has changed layout - let's check if we need to scroll
          // may happen when you paste text, then onSelectionChange will be
          // fired earlier than text actually changes its layout
          scrollFromCurrentPosition()
        }
      },
      [],
    )

    const padding = useDerivedValue(
      () => (enabled && mode === 'insets' ? currentKeyboardFrameHeight.value : 0),
      [enabled, mode],
    )
    // layout mode only: a spacer view whose paddingBottom grows with the keyboard.
    // The `+ 1` ensures the scroll view never reaches its absolute end during animation,
    // avoiding the layout recalculation that triggers on every frame at the boundary.
    // see: https://github.com/kirillzyusko/react-native-keyboard-controller/pull/342
    const layoutSpacerStyle = useAnimatedStyle(
      () =>
        enabled && mode === 'layout'
          ? { paddingBottom: currentKeyboardFrameHeight.value + 1 }
          : {},
      [enabled, mode],
    )

    return (
      <ScrollViewWithBottomPadding
        ref={onRef}
        {...rest}
        bottomPadding={padding}
        scrollEventThrottle={16}
        ScrollViewComponent={ScrollViewComponent}
        onLayout={onScrollViewLayout}
      >
        {children}
        {enabled && mode === 'layout' && <Reanimated.View style={layoutSpacerStyle} />}
      </ScrollViewWithBottomPadding>
    )
  },
)

export default KeyboardAwareScrollView
