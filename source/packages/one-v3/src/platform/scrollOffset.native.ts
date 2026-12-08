import { Value as CoreValue } from '@one/runtime/value/client'
import { PeachInstance } from '@one/runtime/web/react-client'
import {
  resolveScrollOffset,
  useScrollOffsetMount,
  type ScrollOffsetOutputs,
  type ScrollOffsetTarget,
} from './scrollOffsetPlan'

export type { ScrollOffsetOutputs, ScrollOffsetTarget }
export { resolveScrollOffset }

export function mountScrollOffset(
  target: unknown,
  outputs: ScrollOffsetOutputs,
  _inset?: { readonly x?: number; readonly y?: number },
): () => void {
  if (!(target instanceof PeachInstance)) {
    throw new Error('useScrollOffset requires a mounted One element')
  }
  const { container, node } = target
  const releases: (() => void)[] = []
  const release = () => {
    for (const stop of releases) stop()
  }
  try {
    if (outputs.x) {
      if (!(outputs.x instanceof CoreValue))
        throw new Error('useScrollOffset requires One Values on native')
      releases.push(outputs.x.attachScroll(container.core, node, true).release)
    }
    if (outputs.y) {
      if (!(outputs.y instanceof CoreValue))
        throw new Error('useScrollOffset requires One Values on native')
      releases.push(outputs.y.attachScroll(container.core, node, false).release)
    }
  } catch (error) {
    release()
    throw error
  }
  return release
}

export function useScrollOffset(target: ScrollOffsetTarget | undefined) {
  return useScrollOffsetMount(target, mountScrollOffset)
}
