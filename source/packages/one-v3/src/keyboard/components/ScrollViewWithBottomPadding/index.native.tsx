import React, { forwardRef, useEffect } from 'react'
import { Platform } from 'react-native'
import Reanimated, { runOnJS, useSharedValue } from 'react-native-reanimated'
import { ClippingScrollView } from '../../bindings.native'
import {
  useAnimatedProps,
  useAnimatedReaction,
  useAnimatedStyle,
  useDerivedValue,
} from '../../reanimated.native'
import styles from './styles.native'
import type { ScrollViewProps } from 'react-native'
import type { SharedValue } from 'react-native-reanimated'

const OS = Platform.OS

type AnimatedScrollViewProps = React.ComponentProps<typeof Reanimated.ScrollView>

export type AnimatedScrollViewComponent = React.ComponentType<
  AnimatedScrollViewProps & React.RefAttributes<Reanimated.ScrollView>
>

export type ScrollViewContentInsets = {
  top: number
  bottom: number
  left: number
  right: number
}

type ScrollViewWithBottomPaddingProps = {
  ScrollViewComponent: AnimatedScrollViewComponent
  children?: React.ReactNode
  inverted?: boolean
  bottomPadding: SharedValue<number>
  /** Padding for scroll indicator insets (excludes blankSpace). Falls back to bottomPadding when not provided. */
  scrollIndicatorPadding?: SharedValue<number>
  /** Absolute Y content offset (iOS only, for KeyboardChatScrollView). */
  contentOffsetY?: SharedValue<number>
  applyWorkaroundForContentInsetHitTestBug?: boolean
  /**
   * Fires whenever the effective content inset changes (combines the static `contentInset`
   * prop with the dynamic keyboard-driven padding). Useful on Android where the synthetic
   * inset is not reflected in `onScroll` events.
   */
  onContentInsetChange?: (insets: ScrollViewContentInsets) => void
} & ScrollViewProps

const ScrollViewWithBottomPadding = forwardRef<
  Reanimated.ScrollView,
  ScrollViewWithBottomPaddingProps
>(
  (
    {
      ScrollViewComponent,
      bottomPadding,
      scrollIndicatorPadding,
      contentInset,
      scrollIndicatorInsets,
      inverted,
      contentOffsetY,
      applyWorkaroundForContentInsetHitTestBug,
      onContentInsetChange,
      children,
      ...rest
    },
    ref,
  ) => {
    const { contentOffset } = rest
    const prevContentOffsetY = useSharedValue<number | null>(null)

    useEffect(() => {
      if (contentOffsetY) {
        contentOffsetY.set(contentOffset?.y ?? 0)
      }
    }, [contentOffsetY, contentOffset?.y])

    const insets = useDerivedValue(() => {
      const dynamicTop = inverted ? bottomPadding.value : 0
      const dynamicBottom = !inverted ? bottomPadding.value : 0

      return {
        top: dynamicTop + (contentInset?.top || 0),
        bottom: dynamicBottom + (contentInset?.bottom || 0),
        left: contentInset?.left || 0,
        right: contentInset?.right || 0,
      } satisfies ScrollViewContentInsets
    }, [
      inverted,
      contentInset?.top,
      contentInset?.bottom,
      contentInset?.left,
      contentInset?.right,
    ])

    useAnimatedReaction(
      () => insets.value,
      (current, previous) => {
        if (!onContentInsetChange) {
          return
        }
        if (
          previous &&
          current.top === previous.top &&
          current.bottom === previous.bottom &&
          current.left === previous.left &&
          current.right === previous.right
        ) {
          return
        }
        runOnJS(onContentInsetChange)(current)
      },
      [onContentInsetChange],
    )

    const animatedProps = useAnimatedProps(() => {
      const indicatorPadding = scrollIndicatorPadding ?? bottomPadding
      const indicatorTop =
        (inverted ? indicatorPadding.value : 0) + (scrollIndicatorInsets?.top || 0)
      const indicatorBottom =
        (!inverted ? indicatorPadding.value : 0) + (scrollIndicatorInsets?.bottom || 0)

      const result: Record<string, unknown> = {
        contentInset: insets.value,
        scrollIndicatorInsets: {
          bottom: indicatorBottom,
          top: indicatorTop,
          right: scrollIndicatorInsets?.right,
          left: scrollIndicatorInsets?.left,
        },
      }

      if (contentOffsetY) {
        const y = contentOffsetY.value

        // Emit the initialized offset once, then only when the target changes.
        // Inset-only updates must not replay the previous scroll command.
        if (y !== prevContentOffsetY.value) {
          prevContentOffsetY.set(y)
          result.contentOffset = { x: contentOffset?.x ?? 0, y }
        }
      }

      return result
    }, [
      scrollIndicatorInsets?.bottom,
      scrollIndicatorInsets?.top,
      scrollIndicatorInsets?.right,
      scrollIndicatorInsets?.left,
      inverted,
      contentOffsetY,
      contentOffset?.x,
    ])

    const spacerStyle = useAnimatedStyle(() => ({
      height: bottomPadding.value,
      flexShrink: 0,
    }))
    if (OS === 'android') {
      const spacer = (
        <Reanimated.View
          accessibilityElementsHidden
          importantForAccessibility="no"
          style={spacerStyle}
        />
      )
      const { stickyHeaderIndices, onContentSizeChange } = rest
      return (
        <ScrollViewComponent
          ref={ref}
          {...rest}
          stickyHeaderIndices={
            inverted
              ? stickyHeaderIndices?.map((index) => index + 1)
              : stickyHeaderIndices
          }
          onContentSizeChange={(width, height) =>
            onContentSizeChange?.(width, Math.max(0, height - bottomPadding.value))
          }
        >
          {inverted && spacer}
          {children}
          {!inverted && spacer}
        </ScrollViewComponent>
      )
    }

    return (
      <ClippingScrollView
        contentInsetBottom={0}
        contentInsetTop={0}
        applyWorkaroundForContentInsetHitTestBug={
          applyWorkaroundForContentInsetHitTestBug
        }
        style={styles.container}
      >
        <ScrollViewComponent ref={ref} animatedProps={animatedProps} {...rest}>
          {children}
        </ScrollViewComponent>
      </ClippingScrollView>
    )
  },
)

export default ScrollViewWithBottomPadding
