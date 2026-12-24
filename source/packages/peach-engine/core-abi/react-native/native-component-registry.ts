import { provideNativeComponentResolver } from '@one/runtime/react-native/native-view-context'
import { createElement, forwardRef, type ElementType } from 'react'
import { hybridView } from '../native/hybrid-view'
import { configuredView } from './configured-view'
import type { NativeViewConfig as ViewConfig } from '../../../peach-globals/src/nativeViewContract'
import type { ViewProps } from '@one/runtime/react-native/View'

const nativeComponents = new Map<
  string,
  { component: ReturnType<typeof configuredView>; configured: boolean }
>()

function supported(name: string) {
  // react native registers components while loading the host modules.
  const hosts: typeof import('./native-component-hosts') = require('./native-component-hosts')
  return hosts.supportedNativeComponent(name)
}

export function has(name: string) {
  return (
    supported(name) !== null ||
    nativeComponents.get(name)?.configured === true ||
    __peachCall('hasHybridView', name)
  )
}

export function get(name: string, viewConfigProvider?: () => ViewConfig) {
  const registered = nativeComponents.get(name)
  if (registered) return registered.component
  const config = viewConfigProvider?.()
  let host: ElementType | undefined
  const component = forwardRef<unknown, ViewProps>(function NativeComponent(props, ref) {
    if (!host) {
      host = supported(name) ?? undefined
      if (
        !host &&
        process.env.VXRN_PLATFORM === 'android' &&
        config?.validAttributes &&
        name.startsWith('ViewManagerAdapter_')
      ) {
        const {
          androidManagedView,
        }: typeof import('./android-managed-view') = require('./android-managed-view')
        host = androidManagedView(name, config.validAttributes)
      }
      if (!host && __peachCall('hasHybridView', name))
        host = hybridView(name, Object.keys(config?.validAttributes ?? {}))
      if (!host && config?.uiViewClassName === 'RCTView') host = configuredView(config)
      if (!host) {
        throw new Error(`native component ${name} has no core host`)
      }
    }
    return createElement(host, { ...props, ref })
  })
  component.displayName = name
  nativeComponents.set(name, {
    component,
    configured: config?.uiViewClassName === 'RCTView',
  })
  return component
}

provideNativeComponentResolver((name) => get(name))

export function requireNativeComponent(name: string) {
  return get(name)
}
export function codegenNativeComponent(name: string) {
  return get(name)
}
export { default as codegenNativeCommands } from '@one/runtime/native/commands'
export default requireNativeComponent
