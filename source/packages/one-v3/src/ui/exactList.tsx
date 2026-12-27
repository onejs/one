import {
  startTransition,
  useCallback,
  useImperativeHandle,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ComponentType,
  type ReactNode,
} from 'react'
import { edgeDistances } from './listEdges'
import type { VirtualListHandle, VirtualListProps } from './virtualListTypes'

export type ExactListPlatform = {
  backgroundBatch: number
  seekBatch: number
  observeFonts(changed: () => void): () => void
}

export type MeasuredListProps<T> = VirtualListProps<T> & {
  measureIndices?: readonly number[]
  onWindowCommit?: (rows: readonly number[]) => void
}

type Sample<T> = { key: string; index: number; item: T; layout: object }

function matchesSample<T>(
  sample: Sample<T> | undefined,
  index: number,
  item: T,
  layout: object,
) {
  return (
    sample?.index === index && sample.layout === layout && Object.is(sample.item, item)
  )
}

type PendingScroll =
  | {
      kind: 'index'
      key: string
      options: Parameters<VirtualListHandle['scrollToIndex']>[0]
    }
  | { kind: 'end'; options: Parameters<VirtualListHandle['scrollToEnd']>[0] }
  | { kind: 'offset'; options: Parameters<VirtualListHandle['scrollTo']>[0] }

function SampledRow<T>({
  sample,
  commit,
  render,
}: {
  sample: Sample<T>
  commit(sample: Sample<T>): void
  render(item: T, index: number): ReactNode
}) {
  const { key, item, index, layout } = sample
  useLayoutEffect(
    () => commit({ key, item, index, layout }),
    [commit, key, item, index, layout],
  )
  return render(item, index)
}

function measureWindow<T>(
  items: readonly T[],
  keys: readonly string[],
  work: { order: number[] },
  layout: object,
  samples: ReadonlyMap<string, Sample<T>>,
  heights: ReadonlyMap<string, number>,
  progress: { next: number } | undefined,
  active: boolean,
  viewport: number,
  request: PendingScroll | null,
  batchSize: number,
) {
  let next = progress?.next ?? 0
  const knownAt = (index: number) =>
    matchesSample(samples.get(keys[index]!), index, items[index]!, layout)
  const pending: number[] = []
  while (next < work.order.length && knownAt(work.order[next]!)) next++
  if (active)
    for (let i = next; i < work.order.length && pending.length < batchSize; i++) {
      const index = work.order[i]!
      if (!knownAt(index)) pending.push(index)
    }

  let ready = next === work.order.length
  let at = request?.kind === 'offset' ? Math.max(0, request.options.y) : Infinity
  const targetRows: number[] = []
  if (request) {
    const end = request.kind === 'end'
    let extent = 0
    let i = end ? keys.length - 1 : 0
    while (i >= 0 && i < keys.length) {
      const h = heights.get(keys[i]!)
      if (!knownAt(i) || h === undefined) break
      if (request.kind === 'index' && keys[i] === request.key)
        at = Math.max(
          0,
          extent -
            (request.options.viewPosition ?? 0) * (viewport - h) -
            (request.options.viewOffset ?? 0),
        )
      extent += h
      if (end ? extent >= viewport : extent >= at + viewport) {
        ready = true
        break
      }
      i += end ? -1 : 1
    }
    if (ready) {
      if (end) at = 0
      else if (i === keys.length) at = Math.min(at, Math.max(0, extent - viewport))
      let edge = 0
      for (let n = 0; n < keys.length && edge < at + viewport; n++) {
        const index = end ? keys.length - n - 1 : n
        const height = heights.get(keys[index]!) ?? 0
        edge += height
        if (height > 0 && edge > at) targetRows.push(index)
      }
      pending.push(...targetRows)
    }
  }
  const startUnknown = keys.length > 0 && !knownAt(0)
  const endUnknown = keys.length > 0 && !knownAt(keys.length - 1)
  return { next, pending, targetRows, ready, startUnknown, endUnknown }
}

const RESIZE_SETTLE_MS = 150

export function ExactList<T>({
  Host,
  platform,
  ref,
  items,
  itemKey,
  renderItem,
  initialIndex,
  initialRowCount,
  followEnd,
  onRowFrame,
  onViewportLayout,
  onScroll,
  contentInset,
  ...rest
}: VirtualListProps<T> & {
  Host: ComponentType<MeasuredListProps<T>>
  platform: ExactListPlatform
}) {
  const list = useRef<VirtualListHandle>(null)
  const [samples] = useState(() => new Map<string, Sample<T>>())
  const [heights] = useState(() => new Map<string, number>())
  const [request, setRequest] = useState<PendingScroll | null>(null)
  const requestRef = useRef<PendingScroll | null>(null)
  const viewportHeightRef = useRef(0)
  const [viewportHeight, setViewportHeight] = useState(0)
  const [active, setActive] = useState(false)
  const liveLayout = useRef({
    width: -1,
    viewportWidth: -1,
    settledWidth: -1,
    settledViewportWidth: -1,
  })
  const resizeTimer = useRef<ReturnType<typeof setTimeout> | null>(null)
  const [layoutRevision, setLayoutRevision] = useState(0)
  useLayoutEffect(
    () => platform.observeFonts(() => setLayoutRevision((revision) => revision + 1)),
    [platform],
  )
  const layout = useMemo(
    () => ({ layoutRevision, renderItem }),
    [layoutRevision, renderItem],
  )
  const keys = useMemo(
    () => items.map((item, index) => String(itemKey(item, index))),
    [items, itemKey],
  )
  const [membership, setMembership] = useState(() => ({
    keys,
    current: new Set(keys),
    previous: new Set<string>(),
  }))
  const previous = membership.keys === keys ? membership.previous : membership.current
  if (
    membership.keys !== keys &&
    (membership.keys.length !== keys.length ||
      keys.some((key, index) => membership.keys[index] !== key))
  )
    setMembership({ keys, current: new Set(keys), previous })
  const work = useMemo(() => {
    const end = keys.length
    const start = request
      ? request.kind === 'end'
        ? end
        : 0
      : Math.min(
          end,
          initialIndex ?? (followEnd ? Math.max(0, end - (initialRowCount ?? 10)) : 0),
        )
    // newly inserted rows extend the measured content before survivors are remeasured.
    const inserted: number[] = [],
      unseen: number[] = [],
      sampled: number[] = []
    function queue(index: number) {
      if (!request && previous.size && !previous.has(keys[index]!)) inserted.push(index)
      else if (!request && !samples.has(keys[index]!)) unseen.push(index)
      else sampled.push(index)
    }
    for (let index = start; index < end; index++) queue(index)
    for (let index = start - 1; index >= 0; index--) queue(index)
    return {
      order: [...inserted, ...unseen, ...sampled],
      insertedCount: inserted.length,
      extendsEnd: inserted.length > 0 && !previous.has(keys[end - 1]!),
    }
  }, [keys, initialIndex, initialRowCount, followEnd, request, samples, previous])

  const [progress, setProgress] = useState({ work, layout, next: 0 })
  const currentProgress =
    progress.work === work && progress.layout === layout ? progress : undefined
  const catchupBatch =
    followEnd &&
    work.extendsEnd &&
    (currentProgress?.next ?? 0) < work.insertedCount &&
    work.insertedCount > platform.backgroundBatch
      ? Math.min(work.insertedCount, initialRowCount ?? 15)
      : platform.backgroundBatch
  const { next, pending, targetRows, ready, startUnknown, endUnknown } = measureWindow(
    items,
    keys,
    work,
    layout,
    samples,
    heights,
    currentProgress,
    active,
    viewportHeight,
    request,
    request ? platform.seekBatch : catchupBatch,
  )

  const interaction = useRef({
    moving: false,
    hold: false,
    idleFrames: 0,
    startUnknown: false,
    endUnknown: false,
  })
  const published = useRef<() => void>(null)
  const frame = useRef<number | null>(null)
  const schedule = useCallback(() => {
    if (frame.current !== null) return
    frame.current = requestAnimationFrame(() => {
      frame.current = null
      published.current?.()
    })
  }, [])
  const commit = useCallback(
    (sample: Sample<T>) => {
      const { key, index, item, layout } = sample
      const changed = !matchesSample(samples.get(key), index, item, layout)
      if (changed) samples.set(key, sample)
      if (changed || requestRef.current) schedule()
    },
    [samples, schedule],
  )
  const render = useCallback(
    (item: T, index: number) => (
      <SampledRow
        sample={{ key: String(itemKey(item, index)), item, index, layout }}
        render={renderItem}
        commit={commit}
      />
    ),
    [itemKey, layout, renderItem, commit],
  )
  const execute = useCallback(
    (command: PendingScroll) => {
      if (command.kind === 'end') list.current?.scrollToEnd(command.options)
      else if (command.kind === 'offset') list.current?.scrollTo(command.options)
      else {
        const index =
          keys[command.options.index] === command.key
            ? command.options.index
            : keys.indexOf(command.key)
        if (index >= 0) list.current?.scrollToIndex({ ...command.options, index })
      }
    },
    [keys],
  )
  const issued = useRef<PendingScroll | null>(null)
  const destination = useRef<readonly number[]>([])
  const heldWindow = useRef<readonly number[]>([])
  const acknowledge = useCallback((rows: readonly number[]) => {
    heldWindow.current = rows
    const done = issued.current
    if (done && destination.current.every((index) => rows.includes(index))) {
      issued.current = null
      setRequest((current) => (current === done ? null : current))
    }
  }, [])
  useLayoutEffect(() => {
    requestRef.current = request
    interaction.current.startUnknown = startUnknown
    interaction.current.endUnknown = endUnknown
    published.current = () => {
      if (!request && next === work.order.length) return
      const publish = () => setProgress({ work, layout, next })
      const state = interaction.current
      if (request) publish()
      else if (!state.hold) {
        if (state.idleFrames > 0) {
          state.idleFrames--
          schedule()
        } else startTransition(publish)
      }
    }
    if (request?.kind === 'index' && !keys.includes(request.key)) {
      if (issued.current === request) issued.current = null
      setRequest((current) => (current === request ? null : current))
      return
    }
    if (!request || !ready || issued.current === request) return
    destination.current = targetRows
    issued.current = request
    execute(request)
    acknowledge(heldWindow.current)
  })
  useLayoutEffect(() => {
    for (const key of samples.keys())
      if (!membership.current.has(key)) {
        samples.delete(key)
        heights.delete(key)
      }
  }, [membership, samples, heights])
  useLayoutEffect(
    () => () => {
      if (frame.current !== null) cancelAnimationFrame(frame.current)
      if (resizeTimer.current !== null) clearTimeout(resizeTimer.current)
    },
    [],
  )
  const commitWidthNow = useCallback((transition: boolean) => {
    if (resizeTimer.current !== null) {
      clearTimeout(resizeTimer.current)
      resizeTimer.current = null
    }
    const cur = liveLayout.current
    if (cur.width === cur.settledWidth && cur.viewportWidth === cur.settledViewportWidth)
      return
    // the first measurement describes the rows already mounted at that width.
    const resized =
      (cur.settledWidth >= 0 && cur.width !== cur.settledWidth) ||
      (cur.settledViewportWidth >= 0 && cur.viewportWidth !== cur.settledViewportWidth)
    cur.settledWidth = cur.width
    cur.settledViewportWidth = cur.viewportWidth
    const apply = () => {
      setActive(cur.width > 0 || cur.viewportWidth > 0)
      if (resized) setLayoutRevision((revision) => revision + 1)
    }
    if (transition) startTransition(apply)
    else apply()
  }, [])
  const scheduleWidth = useCallback(
    (nextWidth: number | null, nextViewportWidth: number | null) => {
      const cur = liveLayout.current
      let changed = false
      if (nextWidth !== null && nextWidth !== cur.width) {
        cur.width = nextWidth
        changed = true
      }
      if (nextViewportWidth !== null && nextViewportWidth !== cur.viewportWidth) {
        cur.viewportWidth = nextViewportWidth
        changed = true
      }
      if (!changed) return
      const initial =
        (nextWidth !== null && cur.settledWidth <= 0) ||
        (nextViewportWidth !== null && cur.settledViewportWidth <= 0)
      if (initial || requestRef.current) {
        commitWidthNow(false)
        return
      }
      if (resizeTimer.current !== null) clearTimeout(resizeTimer.current)
      resizeTimer.current = setTimeout(() => commitWidthNow(true), RESIZE_SETTLE_MS)
    },
    [commitWidthNow],
  )
  useImperativeHandle(ref, () => {
    const startRequest = (nextRequest: PendingScroll) => {
      requestRef.current = nextRequest
      setViewportHeight(viewportHeightRef.current)
      commitWidthNow(false)
      setRequest(nextRequest)
    }
    return {
      scrollTo: (options) => startRequest({ kind: 'offset', options }),
      scrollToEnd: (options) => startRequest({ kind: 'end', options }),
      scrollToIndex(options) {
        const key = keys[options.index]
        if (key === undefined) throw new RangeError('list index is outside the list')
        startRequest({ kind: 'index', key, options })
      },
    }
  }, [commitWidthNow, keys])
  const reportWidth = useCallback<NonNullable<VirtualListProps<T>['onRowFrame']>>(
    (index, rect) => {
      const key = keys[index]
      if (key !== undefined) heights.set(key, rect.height)
      scheduleWidth(rect.width, null)
      onRowFrame?.(index, rect)
    },
    [heights, keys, onRowFrame, scheduleWidth],
  )
  const reportViewport = useCallback<
    NonNullable<VirtualListProps<T>['onViewportLayout']>
  >(
    (size) => {
      if (size.height !== viewportHeightRef.current) {
        viewportHeightRef.current = size.height
        if (requestRef.current) setViewportHeight(size.height)
      }
      scheduleWidth(null, size.width)
      onViewportLayout?.(size)
    },
    [onViewportLayout, scheduleWidth],
  )
  const handleScroll = useCallback<NonNullable<VirtualListProps<T>['onScroll']>>(
    (event) => {
      const state = interaction.current
      if (event.phase === 'drag-start') {
        state.moving = true
        setRequest((current) => (current === issued.current ? current : null))
      } else if (event.phase === 'momentum-start') state.moving = true
      else if (event.phase === 'drag-end' || event.phase === 'momentum-end')
        state.moving = false
      const { fromStart, fromEnd, viewport } = edgeDistances(event, contentInset)
      // keep measuring only when approaching an edge that still has unmeasured rows.
      const buffered =
        (!state.startUnknown || fromStart > viewport) &&
        (!state.endUnknown || fromEnd > viewport)
      const hold = state.moving && buffered
      // wheel input can arrive without a drag or momentum phase.
      state.idleFrames =
        !state.moving && buffered && event.phase === 'scroll' && event.userInitiated
          ? 2
          : 0
      const resume = state.hold && !hold
      state.hold = hold
      if (resume) published.current?.()
      onScroll?.(event)
    },
    [onScroll, contentInset],
  )
  return (
    <Host
      {...rest}
      measurement="exact"
      contentInset={contentInset}
      ref={list}
      items={items}
      itemKey={itemKey}
      renderItem={render}
      initialIndex={initialIndex}
      initialRowCount={initialRowCount}
      followEnd={followEnd}
      measureIndices={pending}
      onWindowCommit={acknowledge}
      onRowFrame={reportWidth}
      onViewportLayout={reportViewport}
      onScroll={handleScroll}
    />
  )
}
