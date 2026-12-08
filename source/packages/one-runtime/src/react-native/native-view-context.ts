import {
  createContext,
  type ComponentType,
  type Context,
  type RefAttributes,
  type Ref,
} from 'react'
import type { TextProps } from './Text'
import type { ViewProps } from './View'

export type NativeComponentProps = {
  name: string
  props: Record<string, unknown>
  ref: Ref<unknown>
  nativeLeaf?: ComponentType<Record<string, unknown>>
}
type NativeViews = {
  View: 'RCTView' | ComponentType<ViewProps & RefAttributes<unknown>>
  Text: 'sootsim-text' | ComponentType<TextProps & RefAttributes<unknown>>
  Image: 'sootsim-image' | ComponentType<{ [prop: string]: any } & RefAttributes<unknown>>
  renderNativeComponent?: ComponentType<NativeComponentProps>
}

declare global {
  var __peachNativeViewContext: Context<NativeViews> | undefined
}

export const platformNativeViews = {
  View: 'RCTView',
  Text: 'sootsim-text',
  Image: 'sootsim-image',
} satisfies NativeViews

export const NativeViewContext = (globalThis.__peachNativeViewContext ??=
  createContext<NativeViews>(platformNativeViews))

let contextualNativeHostActive = false

export function markContextualNativeHost(): void {
  contextualNativeHostActive = true
}

export function hasContextualNativeHost(): boolean {
  return contextualNativeHostActive
}

// the react native engine registers how a named native component resolves; One's NativeViews hands it to libraries
let nativeComponentResolver:
  | ((name: string) => ComponentType<Record<string, unknown>>)
  | undefined

export function provideNativeComponentResolver(
  resolve: (name: string) => ComponentType<Record<string, unknown>>,
): void {
  nativeComponentResolver = resolve
}

export function resolveNativeComponent(name: string) {
  if (!nativeComponentResolver)
    throw new Error(`native component ${name} has no resolver`)
  return nativeComponentResolver(name)
}
