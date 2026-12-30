import { ListHeights } from '../platform/web/listHeights'
import { BrowserListWindow, loadListPolicy } from '../platform/web/listWindow'

export type ListWindow = {
  // a rendered row's height, replacing the estimate
  measure(index: number, height: number): void
  // a new row count, with every row back at the estimate
  setCount(count: number): void
  // where row `index` starts; offsetOf(count) is the content's height
  offsetOf(index: number): number
  dispose(): void
}

const NO_PINNED: readonly number[] = []

// windows rows the caller renders: One follows the viewport's scroll and reports the rows to
// render, with `overscan` viewport heights of rows beyond it as VirtualList does. web only
export async function createListWindow(
  viewport: HTMLElement,
  options: { count: number; estimatedRowHeight: number; overscan?: number },
  onRange: (range: { first: number; end: number }) => void,
): Promise<ListWindow> {
  const core = await loadListPolicy()
  const { estimatedRowHeight, overscan = 2 } = options
  let heights = new ListHeights(options.count, estimatedRowHeight)
  let revision = 0
  let mounted: Uint32Array = new Uint32Array()
  const window = new BrowserListWindow(core, viewport, (plan) => {
    if (plan.revision !== revision) return
    mounted = plan.rows
    onRange({ first: plan.first, end: plan.end })
    window.acknowledge(mounted)
  })
  const configure = () =>
    window.configure(
      heights,
      NO_PINNED,
      mounted,
      overscan,
      revision,
      false,
      0,
      viewport.clientHeight,
    )
  const resize = new ResizeObserver(configure)
  resize.observe(viewport)
  configure()
  return {
    measure(index, height) {
      if (heights.measuredHeight(index) === height) return
      heights = heights.withMeasurements(new Map([[index, height]]))
      configure()
    },
    setCount(count) {
      revision++
      mounted = new Uint32Array()
      heights = new ListHeights(count, estimatedRowHeight)
      configure()
    },
    offsetOf: (index) => heights.offset(index),
    dispose() {
      resize.disconnect()
      window.dispose()
    },
  }
}
