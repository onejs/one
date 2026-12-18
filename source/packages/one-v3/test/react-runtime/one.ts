import { createRenderer } from '../../src/react-runtime/reconciler'
import { scheduler } from '../../src/react-runtime/scheduler'
import { memoryHost, type MemoryContainer } from './memory'
import type { RuntimeScheduler } from '../../src/react-runtime/hostContract'

const defaultRenderer = createRenderer(memoryHost, { scheduler })

export function createOneRoot(
  container: MemoryContainer,
  customScheduler?: RuntimeScheduler,
) {
  const renderer = customScheduler
    ? createRenderer(memoryHost, { scheduler: customScheduler })
    : defaultRenderer
  const root = renderer.createRoot(container)
  return {
    render: root.render.bind(root),
    flush: renderer.flushSync,
    flushEffects: root.flushEffects,
    portal: renderer.createPortal,
  }
}
