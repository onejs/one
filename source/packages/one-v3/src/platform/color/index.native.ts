// adapted from expo-router (MIT license) - https://github.com/expo/expo
import { PlatformColor, Platform, type ColorValue } from 'react-native'
import { Material3Color, Material3DynamicColor } from './materialColor.native'
import type { AndroidDynamicMaterialColorType } from './android.dynamic.types'
import type { AndroidStaticMaterialColorType } from './android.material.types'
import type { IOSBaseColor } from './ios.types'

export * from './android.dynamic.types'
export * from './android.material.types'
export * from './ios.types'

function colorLookup<Names extends string>(read: (name: string) => ColorValue | null) {
  const values: Partial<Record<Names, ColorValue | null>> &
    Record<string, ColorValue | null> = {}
  return new Proxy(values, {
    get: (_, name) => (typeof name === 'string' ? read(name) : undefined),
  })
}

export const iosColor = colorLookup<keyof IOSBaseColor>((name) =>
  Platform.OS === 'ios' ? PlatformColor(name) : null,
)
const androidMaterialColor = colorLookup<keyof AndroidStaticMaterialColorType>((name) =>
  Platform.OS === 'android' ? Material3Color(name) : null,
)
const androidDynamicColor = colorLookup<keyof AndroidDynamicMaterialColorType>((name) =>
  Platform.OS === 'android' ? Material3DynamicColor(name) : null,
)

const androidColor = new Proxy(
  {
    get material() {
      return androidMaterialColor
    },
    get dynamic() {
      return androidDynamicColor
    },
  },
  {
    get(target, prop) {
      if (prop in target) return Reflect.get(target, prop)
      if (Platform.OS === 'android' && typeof prop === 'string')
        return PlatformColor('@android:color/' + prop)
      return null
    },
  },
)

export const Color = {
  get ios() {
    return iosColor
  },
  get android() {
    return androidColor
  },
}
