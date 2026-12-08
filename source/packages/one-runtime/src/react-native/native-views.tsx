import {
  createElement,
  useMemo,
  type PropsWithChildren,
  type ComponentType,
  type Ref,
} from 'react'
import { NativeImage } from './native-image'
import { NativeText } from './native-text'
import { NativeView } from './native-view'
import {
  markContextualNativeHost,
  NativeViewContext,
  resolveNativeComponent,
  type NativeComponentProps,
} from './native-view-context'
import type { NativeViewHost } from '@one/runtime/native/nativeViewContract'

const hosts = {
  View: NativeView,
  Text: NativeText,
  Image: NativeImage,
}

function PlatformLeaf({
  Host,
  component,
  props,
  forwarded,
}: {
  Host: NativeViewHost
  component: ComponentType<Record<string, unknown>>
  props: Record<string, unknown>
  forwarded: Ref<unknown>
}) {
  if (props.children != null)
    throw new Error('native leaf cannot contain a React subtree')
  return (
    <Host
      component={component}
      props={{ ...props, style: { position: 'absolute', inset: 0 } }}
      style={props.style}
      ref={forwarded}
    />
  )
}

export function NativeViews({
  children,
  NativeView,
}: PropsWithChildren<{ NativeView?: NativeViewHost }>) {
  markContextualNativeHost()
  const value = useMemo(
    () => ({
      ...hosts,
      renderNativeComponent({
        name,
        props,
        ref,
        nativeLeaf: leaf,
      }: NativeComponentProps) {
        if (leaf && NativeView)
          return (
            <PlatformLeaf
              Host={NativeView}
              component={leaf}
              props={props}
              forwarded={ref}
            />
          )
        return createElement(resolveNativeComponent(name), { ...props, ref })
      },
    }),
    [NativeView],
  )
  return <NativeViewContext value={value}>{children}</NativeViewContext>
}
