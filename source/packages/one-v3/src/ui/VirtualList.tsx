import { createRowPool } from '@one/runtime/globals/row-pool'
import {
  memo,
  startTransition,
  useCallback,
  useImperativeHandle,
  useInsertionEffect,
  useLayoutEffect,
  useMemo,
  useReducer,
  useRef,
  useState,
  type MouseEvent as ReactMouseEvent,
  type ReactNode,
} from 'react'
import { Scroll, type ScrollEvent } from '../platform/Scroll'
import {
  isSeekingScrollEnd,
  seekScrollEnd,
  stopScrollEndSeek,
} from '../platform/scrollEndSeek'
import { ListHeights } from '../platform/web/listHeights'
import {
  BrowserListWindow,
  loadListPolicy,
  type ListPlan,
} from '../platform/web/listWindow'
import { flushDOMRoots } from '../react-runtime/flushRoots'
import { longestIncreasing } from '../react-runtime/longestIncreasing'
import { ExactList, type ExactListPlatform, type MeasuredListProps } from './exactList'
import { ItemProjection, type RowTransition } from './itemProjection'
import { ItemTransition } from './ItemTransition'
import { edgeDistances, followEndContent, useListEdges } from './listEdges'
import { VirtualListPresentation, type MotionRow } from './virtualListMotion'
import { changeMotion, followThreshold } from './virtualListPolicy'
import type { CSSProperties } from '../jsx'
import type { VirtualListHandle, VirtualListProps } from './virtualListTypes'

export type {
  VirtualListHandle,
  VirtualListMotion,
  VirtualListProps,
} from './virtualListTypes'

const viewportStyle: CSSProperties = { overflowAnchor: 'none', position: 'relative' }
const bodyStyle: CSSProperties = { position: 'relative' }
const motionBodyStyle: CSSProperties = { ...bodyStyle, overflow: 'clip' }
const rowStyle: CSSProperties = { display: 'flow-root' }
const noPinnedIndices: readonly number[] = []
const ownResizeRows = new WeakSet<HTMLElement>()

type ListLayout = {
  heights: ListHeights
  keys: string[]
  top: number
  max: number
  insetLeft: number
  insetTop: number
  offset: number
}
type ExitRow<T> = { item: T; index: number }

type ListModel = {
  keys: string[]
  revision: number
  heights: ListHeights
  measurementRevision: number
}

type RowMeasurement = { index: number; height: number }

function indexForKey(keys: readonly string[], index: number, key: string) {
  return keys[index] === key ? index : keys.indexOf(key)
}

// old indices of the rows an update reordered, leaving out the most rows that kept their order
function movedRows(previous: readonly string[], next: readonly string[]) {
  const shared = Math.min(previous.length, next.length)
  let start = 0
  while (start < shared && previous[start] === next[start]) start++
  let end = 0
  while (end < shared - start && previous.at(-1 - end) === next.at(-1 - end)) end++
  const indices = new Map<string, number>()
  for (let index = start; index < next.length - end; index++)
    indices.set(next[index]!, index)
  const rows: number[] = []
  const places: number[] = []
  for (let row = start; indices.size && row < previous.length - end; row++) {
    const place = indices.get(previous[row]!)
    if (place === undefined) continue
    rows.push(row)
    places.push(place)
  }
  const kept = longestIncreasing(places)
  return new Set(rows.filter((_, index) => !kept[index]))
}

function updateModel(model: ListModel, itemKeys: string[], estimate: number): ListModel {
  const sameKeys =
    model.keys === itemKeys ||
    (model.keys.length === itemKeys.length &&
      model.keys.every((key, index) => key === itemKeys[index]))
  if (sameKeys && Object.is(model.heights.estimate, estimate)) return model

  const indices = new Map<number, number>()
  if (sameKeys) {
    model.heights.forEachChanged(undefined, (index, height) => indices.set(index, height))
  } else {
    const measured = new Map<string, number>()
    model.heights.forEachChanged(undefined, (index, height) =>
      measured.set(model.keys[index]!, height),
    )
    if (measured.size) {
      itemKeys.forEach((key, index) => {
        const height = measured.get(key)
        if (height !== undefined) indices.set(index, height)
      })
    }
  }
  return {
    ...model,
    keys: sameKeys ? model.keys : itemKeys,
    revision: sameKeys ? model.revision : (model.revision + 1) >>> 0,
    heights: new ListHeights(itemKeys.length, estimate).withMeasurements(indices),
  }
}

type ScrollTarget =
  | { y: number }
  | { index: number; key: string; viewPosition: number; viewOffset: number }

function targetOffset(
  target: ScrollTarget,
  layout: ListLayout,
  view: HTMLElement,
  body: HTMLElement,
) {
  const max = Math.max(0, view.scrollHeight - view.clientHeight)
  let offset: number
  if ('y' in target) {
    offset = target.y + layout.insetTop
  } else {
    const index = indexForKey(layout.keys, target.index, target.key)
    if (index < 0) return undefined
    const row = body.querySelector<HTMLElement>(
      `:scope > [data-one-list-index="${index}"]`,
    )
    const start = row
      ? scrollPosition(row, view).y
      : layout.top + layout.heights.offset(index)
    const height =
      row?.offsetHeight ?? layout.heights.measuredHeight(index) ?? layout.heights.estimate
    offset =
      start - target.viewPosition * (view.clientHeight - height) - target.viewOffset
  }
  return Number.isFinite(offset) ? Math.max(0, Math.min(max, offset)) : 0
}

function scrollPosition(node: HTMLElement, viewport: HTMLElement) {
  let x = 0
  let y = 0
  for (let parent = node; parent !== viewport;) {
    x += parent.offsetLeft
    y += parent.offsetTop
    const next = parent.offsetParent
    if (!(next instanceof HTMLElement)) break
    parent = next
  }
  return { x, y }
}

function readRowHeight(row: HTMLElement) {
  return Number.parseFloat(getComputedStyle(row).height)
}

function readMotionRows(
  body: HTMLElement,
  top: number,
  measuredHeight: (key: string, index: number) => number | undefined,
) {
  const rows = new Map<string, MotionRow>()
  let cursorY = top
  for (const element of Array.from(body.children)) {
    if (!(element instanceof HTMLElement) || element.hasAttribute('data-exiting'))
      continue
    const key = element.getAttribute('data-one-list-key')
    if (key === null) {
      cursorY += Number.parseFloat(element.style.height) || 0
      continue
    }
    const index = Number(element.getAttribute('data-one-list-index'))
    const measured = measuredHeight(key, index)
    const height = measured ?? element.offsetHeight
    rows.set(key, {
      element,
      index,
      top: cursorY,
      height,
      measured: measured !== undefined,
    })
    cursorY += height
  }
  return rows
}

const ListRowContent = memo(function ListRowContent<T>({
  binding,
  item,
  index,
  render,
}: {
  binding: {
    transition(intent: RowTransition): void
    ownResize(): () => void
    afterProjection(untilRemoved: AbortSignal): PromiseLike<void>
  }
  item: T
  index: number
  render(item: T, index: number): ReactNode
}) {
  return <ItemProjection value={binding}>{render(item, index)}</ItemProjection>
})

const ListRow = memo(function ListRow<T>({
  item,
  index,
  rowKey,
  selectable,
  selected,
  onClick,
  render,
  stage,
  wait,
  top,
  exit,
}: {
  item: T
  index: number
  rowKey: string
  selectable: boolean
  selected: boolean
  onClick: (event: ReactMouseEvent<HTMLDivElement>) => void
  render(item: T, index: number): ReactNode
  stage(key: string, element: HTMLElement, intent: RowTransition): void
  wait(element: HTMLElement, untilRemoved: AbortSignal): PromiseLike<void>
  top?: number
  exit?: boolean
}) {
  const element = useRef<HTMLDivElement>(null)
  const prevRowKey = useRef(rowKey)
  useLayoutEffect(() => {
    if (prevRowKey.current === rowKey) return
    prevRowKey.current = rowKey
    const node = element.current
    if (!node) return
    if (
      document.activeElement instanceof HTMLElement &&
      node.contains(document.activeElement)
    )
      document.activeElement.blur()
    for (const anim of node.getAnimations?.({ subtree: true }) ?? []) {
      if (typeof CSSTransition !== 'undefined' && anim instanceof CSSTransition)
        anim.cancel()
    }
  }, [rowKey])
  const binding = useMemo(
    () => ({
      transition(intent: RowTransition) {
        if (element.current) stage(rowKey, element.current, intent)
      },
      ownResize() {
        let live = true
        let host: HTMLElement | null = null
        const register = () => {
          if (!live) return
          host = element.current
          if (host) ownResizeRows.add(host)
        }
        if (element.current) register()
        else queueMicrotask(register)
        return () => {
          live = false
          if (host) ownResizeRows.delete(host)
        }
      },
      afterProjection(untilRemoved: AbortSignal) {
        return element.current ? wait(element.current, untilRemoved) : Promise.resolve()
      },
    }),
    [rowKey, stage, wait],
  )
  return (
    <div
      ref={element}
      data-one-list-key={exit ? undefined : rowKey}
      data-one-list-index={exit ? undefined : index}
      data-selected={selected ? '' : undefined}
      data-exiting={exit ? '' : undefined}
      data-one-exit-key={exit ? rowKey : undefined}
      inert={exit ? true : undefined}
      aria-selected={selectable ? selected : undefined}
      onClick={selectable ? onClick : undefined}
      style={
        exit
          ? {
              ...rowStyle,
              position: 'absolute',
              left: 0,
              right: 0,
              pointerEvents: 'none',
            }
          : top !== undefined
            ? {
                ...rowStyle,
                position: 'absolute',
                top,
                left: 0,
                right: 0,
              }
            : rowStyle
      }
    >
      <ListRowContent binding={binding} item={item} index={index} render={render} />
    </div>
  )
})

const exactPlatform: ExactListPlatform = {
  backgroundBatch: 8,
  seekBatch: 48,
  observeFonts(changed) {
    document.fonts.addEventListener('loadingdone', changed)
    return () => document.fonts.removeEventListener('loadingdone', changed)
  },
}

function WebVirtualList<T>(props: VirtualListProps<T>) {
  if (props.measurement === 'exact')
    return <ExactList {...props} Host={BrowserList} platform={exactPlatform} />
  return <BrowserList {...props} />
}

function BrowserList<T>({
  items,
  itemKey,
  itemType,
  renderItem,
  estimatedRowHeight = 0,
  measurement,
  measureIndices,
  onWindowCommit,
  overscan = 2,
  initialRowCount = 10,
  followEnd = false,
  motion,
  initialIndex,
  pinnedIndices = noPinnedIndices,
  onRange,
  onRowFrame,
  onStartReached,
  onEndReached,
  onSelectItem,
  isItemSelectable,
  selectedKey,
  header,
  footer,
  empty,
  contentStyle,
  contentInset,
  ref,
  onScroll,
  onScrollOffsetChange,
  'data-testid': testID,
  showsScrollIndicator = true,
  style,
  ...scrollProps
}: MeasuredListProps<T>) {
  const estimate = measurement === 'exact' ? 0 : estimatedRowHeight
  const seedIndex =
    initialIndex ?? (followEnd ? Math.max(0, items.length - initialRowCount) : 0)
  if (!Number.isInteger(initialRowCount) || initialRowCount < 0)
    throw new Error('initialRowCount must be a nonnegative integer')
  if (!Number.isInteger(seedIndex) || seedIndex < 0)
    throw new Error('initialIndex must be a nonnegative integer')

  const reachEdges = useListEdges({ onStartReached, onEndReached }, items.length)
  const viewport = useRef<HTMLDivElement>(null)
  const headerRef = useRef<HTMLDivElement>(null)
  const footerRef = useRef<HTMLDivElement>(null)
  const body = useRef<HTMLDivElement>(null)
  const [revision, resized] = useReducer((value: number) => value + 1, 0)
  const itemKeys = useMemo(
    () => items.map((item, index) => String(itemKey(item, index))),
    [items, itemKey],
  )
  const [previousModel, setModel] = useState<ListModel>(() => ({
    keys: itemKeys,
    revision: 0,
    heights: new ListHeights(itemKeys.length, estimate),
    measurementRevision: 0,
  }))
  const model = updateModel(previousModel, itemKeys, estimate)
  if (model !== previousModel) setModel(model)
  const { keys, revision: modelRevision, heights } = model
  const pending = useRef({ revision: 0, rows: new Map<string, RowMeasurement>() })
  const measure = useCallback((measurements: ReadonlyMap<string, RowMeasurement>) => {
    const next = pending.current
    for (const [key, row] of measurements) next.rows.set(key, row)
    // keep the whole pending batch when a layout update overtakes an observer update.
    const batch = new Map(next.rows)
    const measurementRevision = ++next.revision
    setModel((current) => {
      const byIndex = new Map<number, number>()
      for (const [key, row] of batch) {
        const index = indexForKey(current.keys, row.index, key)
        if (index !== -1) byIndex.set(index, row.height)
      }
      return {
        ...current,
        heights: current.heights.withMeasurements(byIndex),
        measurementRevision,
      }
    })
  }, [])
  const previous = useRef<ListLayout>(null)
  const contentInsetRef = useRef(contentInset)
  const anchorOffset = useRef<{ exact: number; applied: number }>(null)
  const controller = useRef<BrowserListWindow>(null)
  const threshold = useMemo(() => followThreshold(followEnd, 24), [followEnd])
  const following = useRef(Boolean(threshold))
  const lastLayoutOffset = useRef<number>(undefined)
  const atEnd = useCallback(
    (offset: number, max: number, height: number) =>
      threshold !== undefined &&
      max - offset <= threshold.value * (threshold.relative ? height : 1),
    [threshold],
  )
  const motionEnabled = Boolean(motion)
  const presentation = useRef<VirtualListPresentation>(null)
  const transitions = useRef(new Map<string, RowTransition & { height: number }>())
  const stageTransition = useCallback(
    (key: string, element: HTMLElement, intent: RowTransition) => {
      const index = Number(element.dataset.oneListIndex)
      const height = readRowHeight(element)
      const layout = previous.current
      const oldIndex = layout ? indexForKey(layout.keys, index, key) : -1
      if (
        !layout ||
        oldIndex === -1 ||
        layout.heights.measuredHeight(oldIndex) === height
      )
        return
      transitions.current.set(key, { ...intent, height })
      // publish this commit's measured height before the resize observer runs.
      measure(new Map([[key, { index, height }]]))
    },
    [measure],
  )
  const waitForProjection = useCallback(
    (element: HTMLElement, untilRemoved: AbortSignal) =>
      presentation.current?.wait(element, untilRemoved) ?? Promise.resolve(),
    [],
  )
  const [exits, setExits] = useState(new Map<string, ExitRow<T>>())
  const exitRuns = useRef(new Map<string, (reopened?: boolean) => void>())
  const releaseExit = useCallback((key: string, entry: ExitRow<T>) => {
    setExits((current) => {
      if (current.get(key) !== entry) return current
      const next = new Map(current)
      next.delete(key)
      return next
    })
  }, [])
  useLayoutEffect(() => {
    if (!motionEnabled) return
    const state = new VirtualListPresentation()
    const runs = exitRuns.current
    presentation.current = state
    return () => {
      state.dispose()
      presentation.current = null
      for (const cancel of runs.values()) cancel()
      runs.clear()
    }
  }, [motionEnabled])
  const animationFrame = useRef<number | null>(null)
  const pendingScroll = useRef<{ target: ScrollTarget; animated?: boolean } | null>(null)
  const stopAnimation = useCallback(() => {
    if (animationFrame.current !== null) cancelAnimationFrame(animationFrame.current)
    animationFrame.current = null
    pendingScroll.current = null
  }, [])
  useLayoutEffect(() => stopAnimation, [stopAnimation])

  const coverJump = useCallback(() => {
    const current = controller.current
    if (!current) return false
    if (current.covered()) return true
    // jumps can run inside layout effects. flush after the commit and before paint.
    queueMicrotask(() => {
      if (controller.current === current) flushDOMRoots(() => current.coverJump())
    })
    return false
  }, [])

  const scrollToTarget = useCallback(
    (target: ScrollTarget, animated = true) => {
      stopAnimation()
      const view = viewport.current
      const rows = body.current
      const layout = previous.current
      if (!view || !rows || !layout) return
      const destination = targetOffset(target, layout, view, rows)
      if (destination === undefined) return
      stopScrollEndSeek(view)
      const inset = contentInsetRef.current
      following.current = atEnd(
        destination,
        view.scrollHeight - view.clientHeight,
        view.clientHeight - (inset?.top ?? 0) - (inset?.bottom ?? 0),
      )
      const left = layout.insetLeft
      let offset = view.scrollTop
      const distance = Math.abs(destination - offset)
      if (!animated || !distance) {
        view.scrollTo({ left, top: destination, behavior: 'instant' })
        coverJump()
        return
      }
      const duration = Math.min(500, 180 + Math.sqrt(distance) * 5)
      const start = performance.now()
      let progress = 0
      const advance = (time: number) => {
        const layout = previous.current!
        const remainingTarget = targetOffset(target, layout, view, rows)
        const current = view.scrollTop
        const clamped = Math.min(offset, view.scrollHeight - view.clientHeight)
        if (remainingTarget === undefined || Math.abs(clamped - current) > 1) {
          animationFrame.current = null
          return
        }
        if (progress === 1 && Math.abs(remainingTarget - current) <= 1) {
          animationFrame.current =
            controller.current?.covered() === false
              ? requestAnimationFrame(advance)
              : null
          return
        }
        const elapsed = Math.max(0, Math.min(1, (time - start) / duration))
        const nextProgress = elapsed * elapsed * (3 - 2 * elapsed)
        // spend the next fraction of the remaining motion on the latest measured target
        const fraction =
          nextProgress === 1 ? 1 : (nextProgress - progress) / (1 - progress)
        view.scrollTo({
          left,
          top: current + (remainingTarget - current) * fraction,
          behavior: 'instant',
        })
        offset = view.scrollTop
        coverJump()
        progress = nextProgress
        animationFrame.current = requestAnimationFrame(advance)
      }
      animationFrame.current = requestAnimationFrame(advance)
    },
    [atEnd, stopAnimation, coverJump],
  )
  const chromeSizes = useRef<{
    viewport?: { width: number; height: number }
    header?: { width: number; height: number }
    footer?: { width: number; height: number }
  }>({})
  const onRowFrameRef = useRef(onRowFrame)
  // event callbacks read latest through refs, so the handlers handed to the
  // scroll view keep one identity and range notices fire on range changes
  // alone: a fresh inline callback from the parent re-binds and re-fires
  // nothing.
  const onRangeRef = useRef(onRange)
  const onScrollRef = useRef(onScroll)
  const onScrollOffsetChangeRef = useRef(onScrollOffsetChange)
  const onSelectItemRef = useRef(onSelectItem)
  const isItemSelectableRef = useRef(isItemSelectable)
  const itemsRef = useRef(items)
  useLayoutEffect(() => {
    onRowFrameRef.current = onRowFrame
    contentInsetRef.current = contentInset
    onRangeRef.current = onRange
    onScrollRef.current = onScroll
    onScrollOffsetChangeRef.current = onScrollOffsetChange
    onSelectItemRef.current = onSelectItem
    isItemSelectableRef.current = isItemSelectable
    itemsRef.current = items
  }, [
    onRowFrame,
    contentInset,
    onRange,
    onScroll,
    onScrollOffsetChange,
    onSelectItem,
    isItemSelectable,
    items,
  ])
  // one click identity for every row, reading the committed item for the
  // clicked index, so an unchanged re-render updates no row's props.
  const handleRowClick = useCallback((event: ReactMouseEvent<HTMLDivElement>) => {
    const select = onSelectItemRef.current
    if (!select) return
    const index = Number(event.currentTarget.getAttribute('data-one-list-index'))
    const item = itemsRef.current[index]!
    const check = isItemSelectableRef.current
    if (check && !check(item, index)) return
    select(item, index)
  }, [])
  const observation = useRef<{ observer: ResizeObserver; rows: Set<Element> } | null>(
    null,
  )
  const [plan, setPlan] = useState<(ListPlan & { keys: readonly string[] }) | null>(null)
  const [loadError, failLoad] = useState<Error | null>(null)
  const committedModel = useRef(model)
  useLayoutEffect(() => {
    committedModel.current = model
  }, [model])
  useLayoutEffect(() => {
    const view = viewport.current!
    let live = true
    void loadListPolicy().then(
      (core) => {
        if (!live) return
        controller.current = new BrowserListWindow(core, view, (next) => {
          const committed = committedModel.current
          if (next.revision !== committed.revision) return
          const applied = { ...next, keys: committed.keys }
          if (next.urgent) setPlan(applied)
          else startTransition(() => setPlan(applied))
        })
        resized()
      },
      (error: unknown) => {
        if (live) failLoad(error instanceof Error ? error : new Error(String(error)))
      },
    )
    return () => {
      live = false
      controller.current?.dispose()
      controller.current = null
    }
  }, [])
  const first = Math.min(plan?.first ?? seedIndex, items.length)
  const end = Math.min(plan?.end ?? seedIndex + initialRowCount, items.length)
  const pins = useMemo(() => {
    const indices = new Set<number>()
    for (const index of pinnedIndices) {
      if (!Number.isInteger(index) || index < 0)
        throw new Error('invalid pinned list index')
      if (index < items.length) indices.add(index)
    }
    return Array.from(indices).sort((a, b) => a - b)
  }, [items.length, pinnedIndices])
  const planned = useMemo(() => {
    if (plan?.revision === modelRevision) return plan.rows
    const indices = new Set(pins)
    if (plan) {
      const positions = new Map(keys.map((key, index) => [key, index]))
      for (const row of plan.rows) {
        const index = positions.get(plan.keys[row]!)
        if (index !== undefined) indices.add(index)
      }
      for (const key of exits.keys()) {
        const index = positions.get(key)
        if (index !== undefined) indices.add(index)
      }
      // let mutations that intersect the window measure in this commit.
      // the normal range calculation still owns the following frames.
      if (indices.size) {
        const retained = Array.from(indices)
        const first = Math.min(...retained)
        const last = Math.max(...retained)
        let inserts = initialRowCount
        for (let index = first; index <= last && inserts > 0; index++)
          if (!indices.has(index)) {
            indices.add(index)
            inserts--
          }
      }
      if (followEnd && plan.end === plan.keys.length)
        for (
          let index = Math.max(0, keys.length - initialRowCount);
          index < keys.length;
          index++
        )
          indices.add(index)
    } else {
      for (let index = first; index < end; index++) indices.add(index)
    }
    return Array.from(indices).sort((a, b) => a - b)
  }, [plan, modelRevision, pins, keys, first, end, initialRowCount, followEnd, exits])
  const mounted = useMemo(() => {
    if (!measureIndices) return planned
    const visible = Array.from(planned).filter(
      (i) => heights.measuredHeight(i) !== undefined || !plan,
    )
    return [...new Set([...visible, ...measureIndices, ...pins])].sort((a, b) => a - b)
  }, [planned, measureIndices, heights, plan, pins])
  useLayoutEffect(() => {
    if (onWindowCommit) onWindowCommit(Array.from(planned))
  }, [onWindowCommit, planned])
  const [lastWindow, setLastWindow] = useState({ keys, items, mounted })
  const canRetain = Boolean(motion && changeMotion(motion, 'remove'))
  const itemsByKey = useMemo(() => new Set(keys), [keys])
  if (lastWindow.keys !== keys && canRetain) {
    const next = new Map(exits)
    for (const index of lastWindow.mounted) {
      const key = lastWindow.keys[index]!
      if (!itemsByKey.has(key) && !next.has(key))
        next.set(key, { item: lastWindow.items[index]!, index })
    }
    if (next.size !== exits.size) setExits(next)
  }
  if (
    lastWindow.keys !== keys ||
    lastWindow.items !== items ||
    lastWindow.mounted !== mounted
  )
    setLastWindow({ keys, items, mounted })

  const mountedInLayout = useRef(mounted)
  const measurementPending = useRef(false)
  useLayoutEffect(() => {
    // the scroll event from following the end below can arrive before the resize
    // observer reports newly mounted rows, so ranging it on estimates unmounts them
    // before they are ever measured and the list mounts and empties every frame.
    mountedInLayout.current = mounted
    measurementPending.current = model.measurementRevision !== pending.current.revision
    if (measurementPending.current) return
    pending.current.rows.clear()
    if (
      !measureIndices?.length &&
      !mounted.some((index) => heights.measuredHeight(index) === undefined)
    )
      return
    const measurements = new Map<string, RowMeasurement>()
    for (const element of Array.from(body.current!.children)) {
      if (!(element instanceof HTMLElement)) continue
      const key = element.getAttribute('data-one-list-key')
      if (key === null) continue
      const index = Number(element.getAttribute('data-one-list-index'))
      const before = heights.measuredHeight(index)
      if (before === undefined || measureIndices?.includes(index)) {
        const height = readRowHeight(element)
        if (height !== before) measurements.set(key, { index, height })
      }
    }
    if (measurements.size) {
      measurementPending.current = true
      measure(measurements)
    }
  }, [heights, measure, measureIndices, model.measurementRevision, mounted])

  const motionRows = motionEnabled ? mounted : undefined
  const reportRange = Boolean(onRange)
  useLayoutEffect(() => {
    if (measurementPending.current) return
    const view = viewport.current!
    const clientHeight = view.clientHeight
    let scrollTop = view.scrollTop
    const top = scrollPosition(body.current!, view).y
    const max = Math.max(0, view.scrollHeight - clientHeight)
    const insetTop = contentInset?.top ?? 0
    const insetBottom = contentInset?.bottom ?? 0
    const effectiveHeight = Math.max(0, clientHeight - insetTop - insetBottom)
    if (!chromeSizes.current.viewport) {
      const headerNode = headerRef.current
      const footerNode = footerRef.current
      chromeSizes.current = {
        viewport: { width: view.clientWidth, height: clientHeight },
        header: headerNode
          ? { width: headerNode.clientWidth, height: headerNode.clientHeight }
          : undefined,
        footer: footerNode
          ? { width: footerNode.clientWidth, height: footerNode.clientHeight }
          : undefined,
      }
    }
    const old = previous.current
    const correction = anchorOffset.current
    anchorOffset.current = null
    // the animated target owns the offset while rows remeasure
    const seeking = isSeekingScrollEnd(view)
    let anchorIndex = keys.length
    const changed = new Map<string, RowTransition>()
    let requested:
      | {
          index: number
          oldStart: number
          start: number
          height: number
          anchor: RowTransition['anchor']
        }
      | undefined
    if (old && transitions.current.size) {
      for (const [key, intent] of transitions.current) {
        const oldIndex = old.keys.indexOf(key)
        const index = indexForKey(keys, oldIndex, key)
        if (index < 0 || oldIndex < 0) {
          transitions.current.delete(key)
          continue
        }
        const height = heights.measuredHeight(index)
        const oldHeight = old.heights.measuredHeight(oldIndex)
        if (height === undefined || height === oldHeight) continue
        transitions.current.delete(key)
        if (Math.abs(height - intent.height) > 0.5 || oldHeight === undefined) continue
        changed.set(key, intent)
        const oldStart = old.top + old.heights.offset(oldIndex)
        if (
          !intent.anchor ||
          oldStart >= old.offset + clientHeight - insetBottom ||
          oldStart + oldHeight <= old.offset + insetTop ||
          (requested && requested.oldStart <= oldStart)
        )
          continue
        requested = {
          index,
          oldStart,
          start: top + heights.offset(index),
          height,
          anchor: intent.anchor,
        }
      }
    }
    if (animationFrame.current === null && !seeking) {
      if (!threshold) following.current = false
      else if (!old) following.current = true
      if (
        requested &&
        old &&
        !presentation.current?.scrolling &&
        !(
          following.current &&
          requested.anchor === 'reveal' &&
          requested.start >= max + insetTop &&
          requested.start < max + clientHeight - insetBottom
        )
      ) {
        const { index, oldStart, start, height, anchor } = requested
        let target = old.offset + start - oldStart
        if (anchor === 'reveal') {
          const header = start - insetTop
          target =
            height >= effectiveHeight
              ? header
              : Math.min(
                  header,
                  Math.max(target, start + height - clientHeight + insetBottom),
                )
        }
        target = Math.max(0, Math.min(max, target))
        anchorIndex = index
        // an anchored change that lands the reader on the end follows it again
        following.current = Boolean(threshold) && target >= max - 0.5
        view.scrollTop = target
        scrollTop = view.scrollTop
      } else if (following.current) {
        if (scrollTop !== max) {
          view.scrollTop = max
          scrollTop = max
        }
      } else if (old && (followEnd || (scrollTop > 0 && scrollTop >= old.top))) {
        // an end-following list grows above the reader, so it keeps the first
        // visible row in place even while the header is in view.
        const pendingOffset = correction?.applied === scrollTop ? correction : null
        const position = pendingOffset?.exact ?? scrollTop
        // scrollTop rounds to a pixel, while row measurements keep their fractions.
        let visible = controller.current?.indexAt(
          Math.max(position + insetTop, old.top) - old.top + 0.5,
        )
        // a row can be replaced by a regrouped key or move away; anchor to the first visible
        // row that stayed.
        const moved = old.keys === keys ? undefined : movedRows(old.keys, keys)
        let index = -1
        while (
          visible !== undefined &&
          visible < old.keys.length &&
          old.heights.offset(visible) < position - old.top + clientHeight - insetBottom
        ) {
          index = indexForKey(keys, visible, old.keys[visible]!)
          if (
            index !== -1 &&
            !moved?.has(visible) &&
            old.heights.measuredHeight(visible) !== undefined
          )
            break
          index = -1
          visible++
        }
        if (visible !== undefined && index !== -1) {
          anchorIndex = index
          const delta =
            top - old.top + heights.offset(index) - old.heights.offset(visible)
          if (delta) {
            const target = Math.max(0, Math.min(max, position + delta))
            view.scrollTop = target
            scrollTop = view.scrollTop
            anchorOffset.current = { exact: target, applied: scrollTop }
          } else {
            anchorOffset.current = pendingOffset
          }
        }
      }
    }
    lastLayoutOffset.current = scrollTop
    previous.current = {
      heights,
      keys,
      top,
      max,
      insetLeft: contentInset?.left ?? 0,
      insetTop,
      offset: scrollTop,
    }
    const state = presentation.current
    const exitingFrames =
      canRetain && old && old.keys !== keys && exits.size
        ? state?.removals(itemsByKey)
        : undefined
    if (motion && state) {
      const rows = readMotionRows(body.current!, top, (_, index) =>
        heights.measuredHeight(index),
      )
      for (const [key, row] of rows)
        if (ownResizeRows.has(row.element)) changed.set(key, { resize: null })
      state.update(
        motion,
        {
          keys,
          heights,
          rows,
          offset: scrollTop,
          top: scrollTop + insetTop,
          height: effectiveHeight,
        },
        changed,
        anchorIndex,
        animationFrame.current !== null || seeking,
      )
      for (const element of body.current!.querySelectorAll<HTMLElement>(
        ':scope > [data-one-exit-key]',
      )) {
        const key = element.dataset.oneExitKey!
        const entry = exits.get(key)
        if (!entry || exitRuns.current.has(key)) continue
        const frame = exitingFrames?.get(key)
        if (!frame || !old) {
          releaseExit(key, entry)
          continue
        }
        const exitTop = frame.top - old.offset + scrollTop
        element.style.top = `${exitTop - top}px`
        const cancel = state.exit(element, motion, { ...frame, top: exitTop }, () => {
          exitRuns.current.delete(key)
          releaseExit(key, entry)
        })
        exitRuns.current.set(key, cancel)
      }
    }
    for (const [key, cancel] of exitRuns.current) {
      if (itemsByKey.has(key) || !exits.has(key) || !canRetain) {
        cancel(itemsByKey.has(key))
        exitRuns.current.delete(key)
        const entry = exits.get(key)
        if (entry) releaseExit(key, entry)
      }
    }
    reachEdges({ fromStart: scrollTop, fromEnd: max - scrollTop, viewport: clientHeight })
    controller.current?.configure(
      heights,
      pins,
      mountedInLayout.current,
      overscan,
      modelRevision,
      reportRange,
      top,
      clientHeight,
    )
    const queued = pendingScroll.current
    if (queued) {
      scrollToTarget(queued.target, queued.animated)
      if (!queued.animated) {
        lastLayoutOffset.current = view.scrollTop
        previous.current.offset = view.scrollTop
      }
    }
  }, [
    keys,
    items,
    motion,
    motionRows,
    heights,
    revision,
    followEnd,
    threshold,
    contentInset,
    contentStyle,
    pins,
    overscan,
    modelRevision,
    reportRange,
    reachEdges,
    exits,
    canRetain,
    itemsByKey,
    releaseExit,
    scrollToTarget,
  ])

  useLayoutEffect(() => {
    if (!measurementPending.current) controller.current?.acknowledge(mounted)
  }, [mounted, heights])

  useLayoutEffect(() => {
    onRangeRef.current?.({ first, end })
  }, [first, end])

  useLayoutEffect(() => {
    const view = viewport.current!
    const headerNode = headerRef.current!
    const footerNode = footerRef.current!
    const observer = new ResizeObserver((entries) => {
      const measurements = new Map<string, RowMeasurement>()
      const rowFrame = onRowFrameRef.current
      const inset = contentInsetRef.current
      const knownHeight = (key: string, index: number) => {
        const current = committedModel.current
        return (
          pending.current.rows.get(key)?.height ??
          current.heights.measuredHeight(indexForKey(current.keys, index, key))
        )
      }
      let chromeChanged = false
      for (const entry of entries) {
        const { target, contentRect } = entry
        const key = target.getAttribute('data-one-list-key')
        if (key !== null) {
          if (target.parentElement !== body.current) continue
          const index = Number(target.getAttribute('data-one-list-index'))
          const height = entry.borderBoxSize?.[0]?.blockSize ?? contentRect.height
          if (knownHeight(key, index) !== height) measurements.set(key, { index, height })
          if (rowFrame && target instanceof HTMLElement) {
            const frame = scrollPosition(target, viewport.current!)
            rowFrame(index, {
              x: frame.x - (inset?.left ?? 0),
              y: frame.y - (inset?.top ?? 0),
              width: contentRect.width,
              height,
            })
          }
          continue
        }
        const slot =
          target === viewport.current
            ? 'viewport'
            : target === headerRef.current
              ? 'header'
              : target === footerRef.current
                ? 'footer'
                : undefined
        if (!slot) {
          chromeChanged = true
          continue
        }
        const prev = chromeSizes.current[slot]
        if (
          !prev ||
          prev.width !== contentRect.width ||
          prev.height !== contentRect.height
        ) {
          chromeSizes.current[slot] = {
            width: contentRect.width,
            height: contentRect.height,
          }
          chromeChanged = true
        }
      }
      if (!measurements.size && !chromeChanged) return
      // commit sizes, anchoring and motion together before the resized rows paint.
      flushDOMRoots(() => {
        if (measurements.size) measure(measurements)
        if (chromeChanged) resized()
      })
    })
    observation.current = { observer, rows: new Set() }
    observer.observe(view)
    observer.observe(headerNode)
    observer.observe(footerNode)
    return () => {
      observer.disconnect()
      observation.current = null
    }
  }, [measure])

  useLayoutEffect(() => {
    const active = observation.current
    const container = body.current
    if (!active || !container) return
    const { observer, rows: observed } = active
    for (const row of observed) {
      if (row.parentElement === container && row.hasAttribute('data-one-list-key'))
        continue
      observer.unobserve(row)
      observed.delete(row)
    }
    const children = container.children
    for (let index = 0; index < children.length; index++) {
      const row = children[index]!
      if (observed.has(row) || !row.hasAttribute('data-one-list-key')) continue
      observer.observe(row)
      observed.add(row)
    }
  }, [keys, mounted])

  useImperativeHandle(
    ref,
    (): VirtualListHandle => ({
      scrollTo({ y, animated }) {
        if (measurementPending.current || !previous.current) {
          stopAnimation()
          pendingScroll.current = { target: { y }, animated }
          return
        }
        scrollToTarget({ y }, animated)
      },
      scrollToEnd({ animated = true } = {}) {
        stopAnimation()
        const view = viewport.current
        const rows = body.current
        if (!view || !rows) return
        following.current = Boolean(threshold)
        seekScrollEnd(view, false, animated, coverJump)
      },
      scrollToIndex({ index, animated, viewPosition = 0, viewOffset = 0 }) {
        const currentKeys = committedModel.current.keys
        if (!Number.isInteger(index) || index < 0 || index >= currentKeys.length)
          throw new RangeError('list index is outside the list')
        const target: ScrollTarget = {
          index,
          key: currentKeys[index]!,
          viewPosition,
          viewOffset,
        }
        if (
          measurementPending.current ||
          !previous.current ||
          previous.current.keys !== currentKeys
        ) {
          stopAnimation()
          pendingScroll.current = { target, animated }
          return
        }
        scrollToTarget(target, animated)
      },
    }),
    [scrollToTarget, stopAnimation, threshold, coverJump],
  )

  const handleScroll = useCallback(
    (event: ScrollEvent) => {
      if (event.phase === 'drag-start') stopAnimation()
      const inset = contentInsetRef.current
      const state = presentation.current
      if (state) {
        if (event.phase === 'drag-start' || event.phase === 'momentum-start') {
          state.scrolling = true
          state.cancel()
        } else if (event.phase === 'drag-end' || event.phase === 'momentum-end') {
          state.scrolling = false
        }
        // deferred reports can carry an offset older than the last layout.
        if (event.phase === 'scroll' && viewport.current)
          state.scrolled(viewport.current.scrollTop)
      }
      if (event.phase === 'scroll') {
        reachEdges(edgeDistances(event, inset))
        onScrollOffsetChangeRef.current?.(event.offset.y)
      }
      onScrollRef.current?.({ ...event, followingEnd: following.current })
    },
    [reachEdges, stopAnimation],
  )
  const observeScroll = Boolean(
    followEnd ||
    motionEnabled ||
    onScroll ||
    onScrollOffsetChange ||
    onStartReached ||
    onEndReached,
  )
  const reportScroll = useRef(handleScroll)
  const scrollReports = useRef<{ port: MessagePort; events: ScrollEvent[] }>(null)
  useLayoutEffect(() => {
    reportScroll.current = handleScroll
  }, [handleScroll])
  useLayoutEffect(() => {
    if (!observeScroll) return
    const channel = new MessageChannel()
    const queue: { port: MessagePort; events: ScrollEvent[] } = {
      port: channel.port2,
      events: [],
    }
    channel.port1.onmessage = () => {
      const { events } = queue
      queue.events = []
      for (const event of events) reportScroll.current(event)
    }
    scrollReports.current = queue
    return () => {
      scrollReports.current = null
      channel.port1.close()
      channel.port2.close()
    }
  }, [observeScroll])
  const enqueueScroll = useCallback(
    (event: ScrollEvent) => {
      const view = viewport.current
      const inset = contentInsetRef.current
      if (view && (event.phase === 'scroll' || event.phase === 'drag-end')) {
        const y = event.offset.y + (inset?.top ?? 0)
        if (
          event.userInitiated ||
          (animationFrame.current === null &&
            !isSeekingScrollEnd(view) &&
            y !== lastLayoutOffset.current)
        )
          following.current = atEnd(
            y,
            view.scrollHeight - view.clientHeight,
            view.clientHeight - (inset?.top ?? 0) - (inset?.bottom ?? 0),
          )
        if (previous.current) previous.current.offset = y
      }
      const queue = scrollReports.current
      if (!queue) return
      if (queue.events.length === 0) queue.port.postMessage(0)
      queue.events.push(event)
    },
    [atEnd],
  )

  const [rowPool] = useState(createRowPool)
  const pinSet = useMemo(() => (pins.length ? new Set(pins) : null), [pins])
  const recycledPlan =
    itemType && !motionEnabled
      ? rowPool.plan(
          mounted,
          (index) => keys[index],
          (index) => {
            const raw = itemType(items[index]!, index)
            return `${typeof raw}:${raw}`
          },
          (index) => Boolean(pinSet?.has(index)),
        )
      : undefined
  const nextPool = recycledPlan?.next
  useInsertionEffect(() => {
    rowPool.commit(nextPool)
  }, [rowPool, nextPool])

  if (loadError) throw loadError

  const rows: ReactNode[] = []
  let tail = 0
  if (recycledPlan) {
    for (const { slot, key, index } of recycledPlan.rows) {
      const item = items[index]!
      const selectable =
        Boolean(onSelectItem) && (isItemSelectable ? isItemSelectable(item, index) : true)
      const selected = selectedKey != null && selectedKey === key
      rows.push(
        <ListRow
          key={slot}
          item={item}
          index={index}
          rowKey={key}
          top={heights.offset(index)}
          selectable={selectable}
          selected={selected}
          onClick={handleRowClick}
          render={renderItem}
          stage={stageTransition}
          wait={waitForProjection}
        />,
      )
    }
  } else {
    let next = 0
    for (const index of mounted) {
      const gap = index === next ? 0 : heights.offset(index) - heights.offset(next)
      const key = keys[index]!
      if (gap > 0)
        rows.push(<div key={`gap:${index}`} aria-hidden style={{ height: gap }} />)
      const item = items[index]!
      const selectable =
        Boolean(onSelectItem) && (isItemSelectable ? isItemSelectable(item, index) : true)
      const selected = selectedKey != null && selectedKey === key
      rows.push(
        <ListRow
          key={`row:${key}`}
          item={item}
          index={index}
          rowKey={key}
          selectable={selectable}
          selected={selected}
          onClick={handleRowClick}
          render={renderItem}
          stage={stageTransition}
          wait={waitForProjection}
        />,
      )
      next = index + 1
    }
    tail = heights.offset(items.length) - heights.offset(next)
  }
  for (const [key, retired] of exits) {
    if (!canRetain) break
    if (itemsByKey.has(key)) continue
    rows.push(
      <ListRow
        key={`row:${key}`}
        item={retired.item}
        index={retired.index}
        rowKey={key}
        selectable={false}
        selected={false}
        onClick={handleRowClick}
        render={renderItem}
        stage={stageTransition}
        wait={waitForProjection}
        exit
      />,
    )
  }

  return (
    <Scroll
      {...scrollProps}
      viewportRef={viewport}
      data-testid={testID}
      style={style ? { ...viewportStyle, ...style } : viewportStyle}
      contentStyle={followEnd ? { ...followEndContent, ...contentStyle } : contentStyle}
      contentInset={contentInset}
      showsVerticalScrollIndicator={showsScrollIndicator}
      onScroll={observeScroll ? enqueueScroll : undefined}
    >
      <div ref={headerRef}>{header}</div>
      <div
        ref={body}
        style={
          motionEnabled
            ? motionBodyStyle
            : recycledPlan && items.length > 0
              ? { ...bodyStyle, height: heights.offset(items.length) }
              : bodyStyle
        }
      >
        {rows}
        {tail > 0 ? <div aria-hidden style={{ height: tail }} /> : null}
        {items.length === 0 ? empty : null}
      </div>
      <div ref={footerRef}>{footer}</div>
    </Scroll>
  )
}

export const VirtualList = Object.assign(WebVirtualList, { ItemTransition })
