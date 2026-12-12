import { BarAppearanceContext } from '@one/runtime/ios/bar-appearance'
import { normalizeBarColor, processBarSystemColor } from '@one/runtime/ios/bar-color'
import { processColor, type ColorValue } from 'react-native'
import resolveAssetSource from 'react-native/Libraries/Image/resolveAssetSource'
import type { ComponentType, ContextType } from 'react'

function isColor(value: unknown): value is ColorValue | number {
  return (
    typeof value === 'string' ||
    typeof value === 'number' ||
    typeof value === 'symbol' ||
    (typeof value === 'object' &&
      value !== null &&
      ('semantic' in value || 'dynamic' in value))
  )
}

export const reactNativeBarAppearance = {
  resolveImage(source) {
    const resolved = resolveAssetSource(source)
    return resolved && 'uri' in resolved ? resolved : null
  },
  normalizeColor: normalizeBarColor,
  processColor: (value) =>
    processBarSystemColor(value) ?? (isColor(value) ? processColor(value) : undefined),
} satisfies ContextType<typeof BarAppearanceContext>

export function withReactNativeBarAppearance<Props extends object>(
  Component: ComponentType<Props>,
) {
  return function ReactNativeBarAppearance(props: Props) {
    return (
      <BarAppearanceContext value={reactNativeBarAppearance}>
        <Component {...props} />
      </BarAppearanceContext>
    )
  }
}
