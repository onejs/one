import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import { processBarColor } from '@one/runtime/ios/bar-color'
import type { StyleProp } from '../style/nativeStyleTypes'
import type {} from '@one/runtime/native/hostCallContract'

const semanticColors = new Set(['label', 'secondaryLabel', 'tertiaryLabel', 'systemRed'])

function isPlatformSwiftColor(
  value: unknown,
): value is Exclude<ReturnType<typeof processBarColor>, number | null | undefined> {
  return (
    value != null &&
    typeof value === 'object' &&
    'semantic' in value &&
    Array.isArray(value.semantic) &&
    value.semantic.length === 1 &&
    typeof value.semantic[0] === 'string' &&
    semanticColors.has(value.semantic[0])
  )
}

export function processSwiftColor(value: unknown): ReturnType<typeof processBarColor> {
  return isPlatformSwiftColor(value) ? value : processBarColor(value)
}

export function flattenSwiftStyle<T extends object>(style: StyleProp<T>) {
  return flattenStyleObject<T>(style)
}

export { swiftSystemVersion } from './swiftSystemVersion.ios'

export function swiftAsyncActionModule() {
  return {
    complete(id: string) {
      __peachCall('swiftUIAsyncAction', id)
    },
    completeString(id: string, value: string | null, error: string | null) {
      __peachCall('swiftUIAsyncAction', id, JSON.stringify({ value, error }))
    },
  }
}

export function isReactNativeChild(_type: unknown) {
  return false
}
