// one/ui on web, and the declarations every platform's one/ui shares
import { createReservedRegionsProvider } from '../platform/adaptive/ReservedRegions'
import { DomView } from '../platform/web/DomView'

export * from './controls'
export * from '../platform/effects/index'
export { Camera } from '../platform/camera/index'
export { Fonts } from '../platform/fonts/index'
export { Glass } from '../platform/ui/Glass'
export { TextInput } from '../platform/universal/TextInput/index'
export { SafeArea } from '../router/safeAreaWeb'
export { createListWindow, type ListWindow } from './listWindow'

export const ReservedRegions = /* @__PURE__ */ Object.freeze({
  Provider: createReservedRegionsProvider(DomView),
})
