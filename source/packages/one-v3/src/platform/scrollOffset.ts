import {
  resolveScrollOffset,
  useScrollOffsetMount,
  type ScrollOffsetOutputs,
  type ScrollOffsetTarget,
} from './scrollOffsetPlan'
import { Values } from './values.web'

export type { ScrollOffsetOutputs, ScrollOffsetTarget }
export { resolveScrollOffset }

export function mountScrollOffset(
  target: unknown,
  outputs: ScrollOffsetOutputs,
  inset?: { readonly x?: number; readonly y?: number },
): () => void {
  if (!(target instanceof HTMLElement)) {
    throw new Error('useScrollOffset requires a mounted DOM element')
  }
  const insetX = inset?.x ?? 0
  const insetY = inset?.y ?? 0
  const sync = () => {
    Values.batch(() => {
      if (outputs.x) outputs.x.sampleScroll(target.scrollLeft - insetX)
      if (outputs.y) outputs.y.sampleScroll(target.scrollTop - insetY)
    })
  }
  sync()
  target.addEventListener('scroll', sync, { passive: true })
  return () => {
    target.removeEventListener('scroll', sync)
  }
}

export function useScrollOffset(target: ScrollOffsetTarget | undefined) {
  return useScrollOffsetMount(target, mountScrollOffset)
}
