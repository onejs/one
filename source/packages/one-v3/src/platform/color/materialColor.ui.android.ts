import type { AndroidDynamicMaterialColorType } from './android.dynamic.types'
import type { AndroidStaticMaterialColorType } from './android.material.types'

declare global {
  function __peachCall(op: 'materialColor', role: string, dynamic: boolean): string
}

function materialRoles<Colors extends object>(dynamic: boolean): Readonly<Colors> {
  return new Proxy(Object.create(null), {
    get: (_, role) =>
      typeof role === 'string' ? __peachCall('materialColor', role, dynamic) : undefined,
  })
}

export const MaterialColor = Object.freeze({
  material: materialRoles<AndroidStaticMaterialColorType>(false),
  dynamic: materialRoles<AndroidDynamicMaterialColorType>(true),
})
