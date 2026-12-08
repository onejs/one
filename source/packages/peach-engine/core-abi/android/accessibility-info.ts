type AccessibilityFlag =
  | 'isAccessibilityServiceEnabled'
  | 'isGrayscaleEnabled'
  | 'isHighTextContrastEnabled'
  | 'isInvertColorsEnabled'
  | 'isReduceMotionEnabled'
  | 'isTouchExplorationEnabled'

declare global {
  function __peachCall(
    op: 'androidAccessibilityInfo',
    query: 'available' | AccessibilityFlag,
  ): number
  function __peachCall(
    op: 'androidAccessibilityInfo',
    query: 'getRecommendedTimeoutMillis' | 'setAccessibilityFocus',
    argument: number,
  ): number
  function __peachCall(
    op: 'androidAccessibilityInfo',
    query: 'announceForAccessibility',
    argument: string,
  ): number
}

function flag(query: AccessibilityFlag) {
  return (receive: (enabled: boolean) => void) =>
    receive(__peachCall('androidAccessibilityInfo', query) !== 0)
}

if (__peachCall('androidAccessibilityInfo', 'available')) {
  globalThis.nativeModuleProxy.AccessibilityInfo = {
    isAccessibilityServiceEnabled: flag('isAccessibilityServiceEnabled'),
    isGrayscaleEnabled: flag('isGrayscaleEnabled'),
    isHighTextContrastEnabled: flag('isHighTextContrastEnabled'),
    isInvertColorsEnabled: flag('isInvertColorsEnabled'),
    isReduceMotionEnabled: flag('isReduceMotionEnabled'),
    isTouchExplorationEnabled: flag('isTouchExplorationEnabled'),
    getRecommendedTimeoutMillis: (timeout: number, receive: (timeout: number) => void) =>
      receive(
        __peachCall('androidAccessibilityInfo', 'getRecommendedTimeoutMillis', timeout),
      ),
    setAccessibilityFocus: (tag: number) =>
      __peachCall('androidAccessibilityInfo', 'setAccessibilityFocus', tag),
    announceForAccessibility: (announcement: string) =>
      __peachCall('androidAccessibilityInfo', 'announceForAccessibility', announcement),
  }
}

export {}
