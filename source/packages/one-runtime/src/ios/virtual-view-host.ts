import { useLayoutEffect, useRef, type RefObject } from 'react'
import type { PeachRect } from '../web/coreContract'
import type { PeachInstance } from '../web/react-client'

export type VirtualModeChange = {
  mode: 0 | 1 | 2
  targetRect: PeachRect
  thresholdRect: PeachRect
}

const handlers = new Map<number, (event: VirtualModeChange) => void>()
declare global {
  var peachVirtualViewEvent: (node: string, event: VirtualModeChange) => void
}
globalThis.peachVirtualViewEvent = (node, event) => handlers.get(Number(node))?.(event)

export function useVirtualViewHost(
  ref: RefObject<PeachInstance | null>,
  initialHidden: boolean,
  renderState: 0 | 1 | 2,
  onModeChange: (instance: PeachInstance, event: VirtualModeChange) => void,
) {
  const latest = useRef(onModeChange)
  useLayoutEffect(() => {
    latest.current = onModeChange
  }, [onModeChange])
  useLayoutEffect(() => {
    const instance = ref.current!
    __peachCall('virtualView', instance.node, Number(initialHidden), renderState)
  }, [initialHidden, renderState, ref])
  useLayoutEffect(() => {
    const instance = ref.current!
    handlers.set(instance.node, (event) => latest.current(instance, event))
    return () => {
      handlers.delete(instance.node)
    }
  }, [ref])
}
