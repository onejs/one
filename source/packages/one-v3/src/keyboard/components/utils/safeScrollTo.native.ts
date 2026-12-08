import { scrollTo } from 'react-native-reanimated'

/**
 * Scrolls only while the animated ref has a native view attached.
 * Supports callable UI refs (Reanimated < 4.7) and object UI refs (4.7+).
 *
 * @param animatedRef - Animated ref attached to the scroll view.
 * @param x - Horizontal scroll offset.
 * @param y - Vertical scroll offset.
 * @param animated - Whether to animate the scroll.
 * @example safeScrollTo(scrollViewRef, 0, 100, false);
 */
export const safeScrollTo: typeof scrollTo = (animatedRef, x, y, animated) => {
  'worklet'

  const ref: unknown = animatedRef
  const node =
    typeof animatedRef === 'function'
      ? animatedRef()
      : ref && typeof ref === 'object' && 'value' in ref && ref.value

  if (!node) {
    return
  }

  scrollTo(animatedRef, x, y, animated)
}
