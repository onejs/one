import {
  nativeAccessibility,
  type NativeAccessibilityProps,
} from '@one/runtime/native/accessibility'
import { nativeRef } from '@one/runtime/native/ref'
import { NativeLeaf, type PeachInstance } from '@one/runtime/web/react-client'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import { createNativeHybrid } from '../../../one-v3/src/platform/nativeHybrid'
type Props = NativeAccessibilityProps & { style?: unknown } & Record<string, unknown>
type Hybrid = Record<string, unknown>

declare global {
  function __peachCall(
    op: 'hybridViewAttach',
    node: PeachInstance['node'],
    name: string,
    hybrid: Hybrid,
  ): void
}

export function hybridView(name: string, attributes: readonly string[]) {
  return forwardRef<unknown, Props>(function HybridView(props, forwarded) {
    const instance = useRef<PeachInstance>(null)
    const hybridRef = useRef<Hybrid | null>(null)
    useImperativeHandle(forwarded, () => nativeRef(instance.current!))
    useLayoutEffect(() => {
      const node = instance.current!.node
      const hybrid = createNativeHybrid(
        name,
        (value): value is Hybrid => typeof value === 'object' && value !== null,
      )
      hybridRef.current = hybrid
      __peachCall('hybridViewAttach', node, name, hybrid)
      return () => {
        __peachCall('hybridViewDrop', node)
        hybridRef.current = null
      }
    }, [])
    useLayoutEffect(() => {
      const node = instance.current!.node
      const hybrid = hybridRef.current!
      __peachCall('hybridViewBefore', node)
      for (const key of attributes) {
        const value = props[key]
        if (key === 'hybridRef') {
          if (
            typeof value === 'object' &&
            value &&
            'f' in value &&
            typeof value.f === 'function'
          )
            value.f(hybrid)
        } else {
          hybrid[key] =
            typeof value === 'object' && value && 'f' in value ? value.f : value
        }
      }
      __peachCall('hybridViewAfter', node)
    })
    return (
      <NativeLeaf
        ref={instance}
        accessibility={nativeAccessibility(props)}
        rnStyle={props.style}
      />
    )
  })
}
