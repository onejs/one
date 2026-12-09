import { Fragment, type ReactNode } from 'react'
export * from '../commands'
export * from '../routes'
export { configureDevMenu } from '../devMenu/configure'
export type {
  DevFeedbackElement,
  DevFeedbackRect,
  DevFeedbackReport,
  DevFeedbackSubmission,
  DevMenuOptions,
} from '../devMenu/types'

export {
  useScrollOffset,
  type ScrollOffsetOutputs,
  type ScrollOffsetTarget,
} from '../platform/scrollOffset.native'
export { useKeyboardValues } from '../platform/keyboardValues.native'
export { useWindowValues, type WindowValues } from '../platform/windowValues.native'
export { useReducedMotion } from '../platform/useReducedMotion'
export {
  ServerJSX,
  isLoaderJSXEnvelope,
  registerLoaderClient,
  registerLoaderClientModule,
  reviveLoaderJSX,
  type LoaderJSXSlots,
} from '../router/loaderJSX'
export { ClientFallback, JSXSlot, renderJSX } from '../router/renderLoaderJSX'
export type { JSXEnvelope } from '../router/loaderJSXTypes'
export { getURL } from '../router/nativeContext'

export const Head = Object.assign((_props: { children?: ReactNode }) => null, {
  Provider: Fragment,
})

export function render(_element: ReactNode) {}

export function watchFile(_path: string) {}

export function getServerData(_key: string): undefined {
  return undefined
}

export function setServerData(_key: string, _value: unknown) {}

export async function setResponseHeaders(_update: (headers: Headers) => void) {}
