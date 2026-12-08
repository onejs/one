// adapted from expo-router (MIT license) - https://github.com/expo/expo
import type { AndroidDynamicMaterialColorType } from './android.dynamic.types'
import type { AndroidStaticMaterialColorType } from './android.material.types'
import type { IOSBaseColor } from './ios.types'

// typed as their own platform reads them; anywhere else each role is null
function unavailableColors<Colors extends object>(): Readonly<Colors> {
  return new Proxy(Object.create(null), { get: () => null })
}

export const iosColor = /* @__PURE__ */ unavailableColors<
  IOSBaseColor & Record<string, string>
>()
export const androidColor = /* @__PURE__ */ new Proxy(
  {
    material: /* @__PURE__ */ unavailableColors<
      AndroidStaticMaterialColorType & Record<string, string>
    >(),
    dynamic: /* @__PURE__ */ unavailableColors<
      AndroidDynamicMaterialColorType & Record<string, string>
    >(),
  },
  {
    get(target, prop) {
      return prop in target ? Reflect.get(target, prop) : null
    },
  },
)
