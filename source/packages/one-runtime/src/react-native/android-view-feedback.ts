import { registerCommands } from '@one/runtime/native/commands'
import { useLayoutEffect, type RefObject } from 'react'
import type { PeachInstance } from '@one/runtime/web/react-client'

declare global {
  function __peachCall(op: 'androidViewFeedback', node: number, props: string): void
  function __peachCall(op: 'androidViewHotspot', node: number, x: number, y: number): void
  function __peachCall(op: 'androidViewPressed', node: number, pressed: boolean): void
}

export function useAndroidViewFeedback(
  instance: RefObject<PeachInstance | null>,
  background: unknown,
  foreground: unknown,
) {
  const spec =
    process.env.VXRN_PLATFORM === 'android' && (background != null || foreground != null)
      ? JSON.stringify({ background, foreground })
      : undefined
  useLayoutEffect(() => {
    if (spec === undefined) return
    const node = instance.current!.node
    __peachCall('androidViewFeedback', node, spec)
    const unregister = registerCommands(node, {
      hotspotUpdate(x, y) {
        if (typeof x !== 'number' || typeof y !== 'number')
          throw new Error('hotspotUpdate requires two coordinates')
        __peachCall('androidViewHotspot', node, x, y)
      },
      setPressed(pressed) {
        if (typeof pressed !== 'boolean') throw new Error('setPressed requires a Boolean')
        __peachCall('androidViewPressed', node, pressed)
      },
    })
    return () => {
      unregister()
      __peachCall('androidViewFeedback', node, '{}')
    }
  }, [instance, spec])
}
