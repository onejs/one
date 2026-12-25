import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { isValue } from '@one/runtime/value/client'
import { CustomEvent } from '@one/runtime/web/dom-events'
import {
  Box,
  ListRow,
  runWithDiscreteEventPriority,
  type PeachInstance,
} from '@one/runtime/web/react-client'
import {
  memo,
  useCallback,
  startTransition,
  useImperativeHandle,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ReactNode,
  type Ref,
} from 'react'
import { useNativeHandle } from '../platform/nativeHandle.ios'
import { resolveScrollOffset } from '../platform/scrollOffset.native'
import { readWindowSize } from '../platform/windowSize.native'
import { startListPreparation } from '../react-runtime/reconciler'
import { edgeDistances, useListEdges } from './listEdges'
import { nativeLayoutDriver } from './nativeListMotion'
import { changeMotion } from './virtualListPolicy'
import type { ScrollEvent } from '../platform/Scroll.ios'
import type {
  VirtualListPrefetchHint,
  VirtualListProps,
  VirtualListRowFrame,
} from './virtualListTypes'
import type {
  NativeContainerEvent,
  NativeContainerSpec,
  PeachNode,
} from '@one/runtime/web/coreContract'

type RowEdits = readonly (readonly [number, number, ...number[]])[]

type TableWindowReport = {
  revision: number
  range?: { first: number; end: number }
  urgentRows?: readonly number[]
  rows?: readonly number[]
  prefetch?: readonly number[]
  urgentEdits?: RowEdits
  edits?: RowEdits
}

declare global {
  function __peachCall(
    op: 'observeTableWindowReport',
    node: PeachNode,
    report: ((event: TableWindowReport) => void) | null,
  ): void
  function __peachCall(
    op: 'containerCommand',
    node: PeachNode,
    name: string,
    payload: string,
  ): void
  function __peachCall(
    op: 'observeTableScrollReport',
    node: PeachNode,
    report: ((event: ScrollEvent) => void) | null,
  ): void
  function __peachCall(op: 'markdownPrefetch', source: string, streaming: number): void
  function __peachCall(
    op: 'imagePrefetch',
    urls: readonly string[],
    width: number,
    height: number,
  ): void
}

const INSET_ADJUSTMENTS = {
  automatic: 0,
  scrollableAxes: 1,
  never: 2,
  always: 3,
} as const
const KEYBOARD_DISMISS_MODES = { none: 0, 'on-drag': 1, interactive: 2 } as const
// uikit places slots in cells. the table and each slot form stacking contexts so
// positioned content moves with its native owner.
const childWrapperBase: CSSProperties = {
  display: 'flex',
  flexDirection: 'column',
  position: 'absolute',
  zIndex: 0,
  top: 0,
  left: 0,
  width: '100%',
}
const NO_PINS: readonly number[] = []

function sameEntries<T>(left: readonly T[] | undefined, right: readonly T[] | undefined) {
  return (
    left === right ||
    (left !== undefined &&
      right !== undefined &&
      left.length === right.length &&
      left.every((value, index) => value === right[index]))
  )
}

function numericPadding(value: unknown): number {
  return typeof value === 'number' && Number.isFinite(value) ? value : 0
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null
}

function rowIndices(value: unknown, length: number): value is number[] {
  return (
    Array.isArray(value) &&
    value.every((index) => Number.isSafeInteger(index) && index >= 0 && index < length)
  )
}

function validRowIndices(rows: readonly number[], length: number): readonly number[] {
  for (let i = 0; i < rows.length; i++) {
    const index = rows[i]!
    if (index < 0 || index >= length) {
      return rows.filter((row) => row >= 0 && row < length)
    }
  }
  return rows
}

const SCROLL_PHASES = new Set<string>([
  'scroll',
  'drag-start',
  'drag-end',
  'momentum-start',
  'momentum-end',
  'scroll-to-top',
] satisfies ScrollEvent['phase'][])

function isScrollPhase(value: unknown): value is ScrollEvent['phase'] {
  return typeof value === 'string' && SCROLL_PHASES.has(value)
}

function parseScrollEvent(payload: Record<string, unknown>): ScrollEvent | null {
  const { phase, offset, velocity, viewport, content, userInitiated } = payload
  if (
    !isScrollPhase(phase) ||
    !isRecord(offset) ||
    !isRecord(velocity) ||
    !isRecord(viewport) ||
    !isRecord(content) ||
    typeof userInitiated !== 'boolean'
  )
    return null
  return {
    phase,
    userInitiated,
    offset: { x: Number(offset.x ?? 0), y: Number(offset.y ?? 0) },
    velocity: { x: Number(velocity.x ?? 0), y: Number(velocity.y ?? 0) },
    viewport: {
      width: Number(viewport.width ?? 0),
      height: Number(viewport.height ?? 0),
    },
    content: { width: Number(content.width ?? 0), height: Number(content.height ?? 0) },
  }
}

function parseRowFrame(value: unknown): VirtualListRowFrame | null {
  if (!isRecord(value)) return null
  if (
    typeof value.x !== 'number' ||
    typeof value.y !== 'number' ||
    typeof value.width !== 'number' ||
    typeof value.height !== 'number'
  ) {
    return null
  }
  return { x: value.x, y: value.y, width: value.width, height: value.height }
}

function isInsetAdjustmentKey(value: unknown): value is keyof typeof INSET_ADJUSTMENTS {
  return (
    value === 'automatic' ||
    value === 'scrollableAxes' ||
    value === 'never' ||
    value === 'always'
  )
}

function dispatchPrefetchHint(hint: VirtualListPrefetchHint | void) {
  if (!hint) return
  if (typeof hint.markdown === 'string' && hint.markdown.length > 0) {
    const text = hint.markdown.includes('\r')
      ? hint.markdown.replace(/\r\n?/g, '\n')
      : hint.markdown
    __peachCall('markdownPrefetch', text.toWellFormed(), 0)
  } else if (Array.isArray(hint.markdown)) {
    for (const part of hint.markdown) {
      if (!part) continue
      const text = part.includes('\r') ? part.replace(/\r\n?/g, '\n') : part
      __peachCall('markdownPrefetch', text.toWellFormed(), 0)
    }
  }
  if (hint.images && hint.images.length > 0) {
    __peachCall(
      'imagePrefetch',
      hint.images,
      hint.imageSize?.width ?? 0,
      hint.imageSize?.height ?? 0,
    )
  }
}

const TableRowSlot = memo(function TableRowSlot<T>({
  render,
  item,
  index,
  style,
}: {
  render(item: T, index: number): ReactNode
  item: T
  index: number
  style: CSSProperties
}) {
  return (
    <ListRow listIndex={index} rnStyle={style}>
      {render(item, index)}
    </ListRow>
  )
})

type TableRowsHandle = {
  apply(report: TableWindowReport): void
}

function TableRows<T>({
  ref,
  items,
  keys,
  render,
  style,
  windowed,
  initialIndex,
  initialCount,
  pinned,
  measureIndices,
  onWindowCommit,
}: {
  ref: Ref<TableRowsHandle>
  items: readonly T[]
  keys: readonly string[]
  render(item: T, index: number): ReactNode
  style: CSSProperties
  windowed: boolean
  initialIndex: number
  initialCount: number
  pinned: readonly number[]
  onWindowCommit?: (indices: readonly number[]) => void
  measureIndices?: readonly number[]
}) {
  const [selection, setSelection] = useState<{
    keys: readonly string[]
    rows: readonly number[]
  } | null>(null)
  const requested = useRef(selection)
  const initial = useMemo(() => {
    if (!windowed) return keys.map((_, index) => index)
    const indices = new Set(pinned.filter((index) => keys[index] !== undefined))
    const end = Math.min(keys.length, initialIndex + initialCount)
    for (let index = Math.max(0, initialIndex); index < end; index++) indices.add(index)
    return Array.from(indices).sort((a, b) => a - b)
  }, [keys, initialCount, initialIndex, pinned, windowed])
  const positions = useMemo(() => {
    const next = new Map<string, number>()
    if (windowed)
      for (let index = 0; index < keys.length; index++) next.set(keys[index]!, index)
    return next
  }, [keys, windowed])
  const rows = useMemo(() => {
    if (!windowed || !selection) return initial
    if (selection.keys === keys) return validRowIndices(selection.rows, items.length)
    // keep the current slots filled until UIKit reports a window for the new keys.
    // also retain the moved rows so keyed scroll anchors keep their content.
    const next = new Set(validRowIndices(selection.rows, items.length))
    for (const row of selection.rows) {
      const key = selection.keys[row]
      if (key === undefined) continue
      const index = positions.get(key)
      if (index !== undefined) next.add(index)
    }
    return next.size ? [...next].sort((a, b) => a - b) : initial
  }, [initial, items.length, keys, positions, selection, windowed])
  const apply = useCallback(
    ({ urgentRows, rows: nextRows, urgentEdits, edits }: TableWindowReport) => {
      const snapshot = (
        fresh: readonly number[] | undefined,
        changes: RowEdits | undefined,
      ) => {
        if (fresh)
          return (requested.current = { keys, rows: validRowIndices(fresh, keys.length) })
        if (!changes || requested.current?.keys !== keys) return undefined
        if (!changes.length) return requested.current
        let next = requested.current.rows
        for (const change of changes) next = next.toSpliced(...change)
        return (requested.current = { keys, rows: validRowIndices(next, keys.length) })
      }
      const urgent = snapshot(urgentRows, urgentEdits)
      if (urgent) runWithDiscreteEventPriority(() => setSelection(urgent), false)
      const next = snapshot(nextRows, edits)
      if (next) {
        const prepare = urgent ? startTransition : startListPreparation
        prepare(() => setSelection(next))
      }
    },
    [keys],
  )
  useImperativeHandle(ref, () => ({ apply }), [apply])

  useLayoutEffect(() => {
    onWindowCommit?.(rows)
  }, [rows, onWindowCommit])
  const mounted = measureIndices?.length
    ? [...new Set([...rows, ...measureIndices])].sort((a, b) => a - b)
    : rows
  return mounted.map((index) => (
    <TableRowSlot
      key={keys[index]!}
      item={items[index]!}
      index={index}
      render={render}
      style={style}
    />
  ))
}

type NativeTableListProps<T> = VirtualListProps<T> & {
  onWindowCommit?: (indices: readonly number[]) => void
  measureIndices?: readonly number[]
  windowed?: boolean
  scrollEnabled?: boolean
}

const DEFAULT_MIN_INITIAL_ROWS = 14
const DEFAULT_MAX_INITIAL_ROWS = 32

function defaultInitialRowCount(estimatedRowHeight: number | undefined) {
  if (typeof __peachCall !== 'function') return DEFAULT_MIN_INITIAL_ROWS
  const height = readWindowSize().height
  if (!Number.isFinite(height) || height <= 0) return DEFAULT_MIN_INITIAL_ROWS
  const rowHeight = Math.max(24, estimatedRowHeight ?? 56)
  return Math.min(
    DEFAULT_MAX_INITIAL_ROWS,
    Math.max(DEFAULT_MIN_INITIAL_ROWS, Math.ceil(height / rowHeight) + 2),
  )
}

export function NativeTableList<T>({
  items,
  itemKey,
  renderItem,
  estimatedRowHeight,
  measurement,
  measureIndices,
  onWindowCommit,
  motion,
  overscan = 2,
  initialRowCount: initialRowCountProp,
  initialIndex = 0,
  pinnedIndices = NO_PINS,
  onRange,
  onRowFrame,
  onStartReached,
  onEndReached,
  onSelectItem,
  isItemSelectable,
  selectedKey,
  navigationSelectionKey,
  prefetchItem,
  prefetchLookahead = 6,
  header,
  footer,
  empty,
  contentStyle,
  contentInset,
  ref,
  onScroll,
  onScrollOffsetChange,
  onViewportLayout,
  onContentLayout,
  onNativeHandle,
  refresh,
  edgeEffects,
  bounces,
  directionalLockEnabled,
  keyboardDismissMode,
  scrollEventThrottle = 16,
  scrollOffset,
  showsScrollIndicator = true,
  style,
  'data-testid': testID,
  'data-one-id': interactionId,
  'data-one-ignore': interactionIgnore,
  windowed = true,
  scrollEnabled = true,
  ...rest
}: NativeTableListProps<T>) {
  const initialRowCount =
    initialRowCountProp ?? defaultInitialRowCount(estimatedRowHeight)
  const containerRef = useRef<PeachInstance>(null)
  const listMotion = useMemo(() => {
    const source = nativeLayoutDriver(changeMotion(motion, 'resize')?.layout)
    if (source?.[0] !== 0) return undefined
    return {
      flags: 1,
      stiffness: source[4]!,
      damping: source[5]!,
      mass: source[6]!,
      durationMs: source[8]!,
    }
  }, [motion])
  const viewportHeight = useRef(0)
  const contentHeight = useRef(0)
  const offsetY = useRef<number | null>(null)
  const [scrollOffsetYId, setScrollOffsetYId] = useState<string>('0')

  useNativeHandle(containerRef, onNativeHandle)

  // a control inside a row keeps its press by stopping it, as it would from a row's onClick.
  const pressStopped = useRef(false)
  useLayoutEffect(() => {
    const began = () => {
      pressStopped.current = true
    }
    const unclaimed = () => {
      pressStopped.current = false
    }
    document.addEventListener('pointerdown', began, true)
    document.addEventListener('pointerdown', unclaimed)
    return () => {
      document.removeEventListener('pointerdown', began, true)
      document.removeEventListener('pointerdown', unclaimed)
    }
  }, [])

  const resolvedOffset = resolveScrollOffset(scrollOffset, 'y')
  const scrollOffsetY = resolvedOffset?.y
  useLayoutEffect(() => {
    const node = containerRef.current
    if (!node || !scrollOffsetY || !isValue(scrollOffsetY)) {
      setScrollOffsetYId('0')
      return
    }
    const attached = scrollOffsetY.attachGesture(node.container.core)
    setScrollOffsetYId(String(attached.id))
    return () => {
      attached.release()
    }
  }, [scrollOffsetY])

  const itemKeys = useMemo(
    () => items.map((item, index) => String(itemKey(item, index))),
    [items, itemKey],
  )
  const itemSelectable = useMemo(() => {
    if (!isItemSelectable) return undefined
    return items.map((item, index) => Boolean(isItemSelectable(item, index)))
  }, [isItemSelectable, items])
  const [previousModel, setPreviousModel] = useState({
    keys: itemKeys,
    selectableFlags: itemSelectable,
    revision: 0,
  })
  const model = useMemo(() => {
    const sameKeys = sameEntries(previousModel.keys, itemKeys)
    if (sameKeys && sameEntries(previousModel.selectableFlags, itemSelectable))
      return previousModel
    return {
      keys: sameKeys ? previousModel.keys : itemKeys,
      selectableFlags: itemSelectable,
      revision: sameKeys ? previousModel.revision : (previousModel.revision + 1) >>> 0,
    }
  }, [itemKeys, itemSelectable, previousModel])
  if (model !== previousModel) setPreviousModel(model)
  const { keys, revision, selectableFlags } = model
  const rowsRef = useRef<TableRowsHandle>(null)

  const reachEdges = useListEdges({ onStartReached, onEndReached }, items.length)
  const edgesEnabled = Boolean(onStartReached || onEndReached)

  const paddingTop = numericPadding(contentStyle?.paddingTop)
  const paddingBottom = numericPadding(contentStyle?.paddingBottom)
  const paddingLeft = numericPadding(contentStyle?.paddingLeft)
  const paddingRight = numericPadding(contentStyle?.paddingRight)

  const combinedInset = useMemo(
    () => ({
      top: contentInset?.top ?? 0,
      right: contentInset?.right ?? 0,
      bottom: contentInset?.bottom ?? 0,
      left: contentInset?.left ?? 0,
    }),
    [contentInset?.bottom, contentInset?.left, contentInset?.right, contentInset?.top],
  )

  const checkEdges = useCallback(() => {
    if (!edgesEnabled) return
    const viewport = viewportHeight.current
    const content = contentHeight.current
    if (!viewport || !content) return
    const start = -combinedInset.top
    const y = offsetY.current ?? start
    reachEdges(
      edgeDistances(
        {
          offset: { x: 0, y },
          viewport: { width: 0, height: viewport },
          content: { width: 0, height: content },
        },
        combinedInset,
      ),
    )
  }, [combinedInset, edgesEnabled, reachEdges])

  const eventState = {
    items,
    revision,
    onSelectItem,
    onRange,
    onRowFrame,
    onScroll,
    onScrollOffsetChange,
    onViewportLayout,
    onContentLayout,
    refresh,
    prefetchItem,
    checkEdges,
  }
  const latestRef = useRef(eventState)
  useLayoutEffect(() => {
    latestRef.current = eventState
  })

  useImperativeHandle(
    ref,
    () => ({
      scrollTo({ y, animated = true }) {
        if (!Number.isFinite(y)) throw new RangeError('scrollTo requires a finite offset')
        if (!containerRef.current) return
        __peachCall(
          'containerCommand',
          containerRef.current.node,
          'scrollTo',
          JSON.stringify({ y, animated }),
        )
      },
      scrollToEnd({ animated = true } = {}) {
        if (!containerRef.current) return
        __peachCall(
          'containerCommand',
          containerRef.current.node,
          'scrollToEnd',
          JSON.stringify({ animated }),
        )
      },
      scrollToIndex({ index, animated = true, viewPosition = 0, viewOffset = 0 }) {
        if (
          !Number.isInteger(index) ||
          index < 0 ||
          index >= latestRef.current.items.length
        )
          throw new RangeError('list index is outside the list')
        if (!Number.isFinite(viewPosition) || !Number.isFinite(viewOffset))
          throw new RangeError('scrollToIndex requires finite offsets')
        if (!containerRef.current) return
        __peachCall(
          'containerCommand',
          containerRef.current.node,
          'scrollToIndex',
          JSON.stringify({ index, animated, viewPosition, viewOffset }),
        )
      },
    }),
    [],
  )

  const handleTableScrollReport = useCallback((scrollEvent: ScrollEvent) => {
    const cur = latestRef.current
    if (scrollEvent.phase === 'scroll') {
      offsetY.current = scrollEvent.offset.y
      cur.checkEdges()
      cur.onScrollOffsetChange?.(scrollEvent.offset.y)
    }
    cur.onScroll?.({ ...scrollEvent, followingEnd: false })
  }, [])
  const handleTableWindowReport = useCallback(function handleTableWindowReport(
    report: TableWindowReport,
  ) {
    const cur = latestRef.current
    const { revision, range, prefetch, rows, urgentRows, edits, urgentEdits } = report
    if (revision !== cur.revision) return
    if (rows || urgentRows || edits || urgentEdits) rowsRef.current?.apply(report)
    if (range) cur.onRange?.(range)
    if (cur.prefetchItem && prefetch) {
      for (const index of prefetch) {
        if (index < cur.items.length)
          dispatchPrefetchHint(cur.prefetchItem(cur.items[index]!, index))
      }
    }
  }, [])
  const handleEvent = useCallback(
    ({ event, payload }: NativeContainerEvent) => {
      const cur = latestRef.current
      if (event === 'select' && pressStopped.current) {
        if (containerRef.current)
          __peachCall(
            'containerCommand',
            containerRef.current.node,
            'restoreSelection',
            '{}',
          )
        return
      }
      if (event === 'highlight') {
        containerRef.current?.dispatchEvent(
          new CustomEvent('one:table-highlight', { bubbles: true, detail: payload }),
        )
        return
      }
      if (event === 'select') {
        const index = Number(payload.index)
        if (Number.isInteger(index) && index >= 0 && index < cur.items.length) {
          cur.onSelectItem?.(cur.items[index]!, index)
        }
        return
      }
      if (event === 'listWindow') {
        if (payload.revision !== cur.revision) return
        const { range, rows, urgentRows, prefetch } = payload
        handleTableWindowReport({
          revision: cur.revision,
          range:
            isRecord(range) &&
            typeof range.first === 'number' &&
            typeof range.end === 'number'
              ? { first: range.first, end: range.end }
              : undefined,
          urgentRows: rowIndices(urgentRows, cur.items.length) ? urgentRows : undefined,
          rows: rowIndices(rows, cur.items.length) ? rows : undefined,
          prefetch:
            cur.prefetchItem && rowIndices(prefetch, cur.items.length)
              ? prefetch
              : undefined,
        })
        return
      }
      if (event === 'scroll') {
        const scrollEvent = parseScrollEvent(payload)
        if (scrollEvent) handleTableScrollReport(scrollEvent)
        return
      }
      if (event === 'viewportLayout') {
        const width = Number(payload.width ?? 0)
        const height = Number(payload.height ?? 0)
        viewportHeight.current = height
        cur.checkEdges()
        cur.onViewportLayout?.({ width, height })
        return
      }
      if (event === 'contentLayout') {
        const width = Number(payload.width ?? 0)
        const height = Number(payload.height ?? 0)
        contentHeight.current = height
        cur.checkEdges()
        cur.onContentLayout?.({ width, height })
        return
      }
      if (event === 'rowFrame') {
        const index = Number(payload.index)
        const frame = parseRowFrame(payload.frame)
        if (Number.isInteger(index) && frame) cur.onRowFrame?.(index, frame)
        return
      }
      if (event === 'refresh') {
        cur.refresh?.onRefresh()
      }
    },
    [handleTableScrollReport, handleTableWindowReport],
  )

  const rawInsetAdjustment: unknown =
    'contentInsetAdjustmentBehavior' in rest
      ? rest.contentInsetAdjustmentBehavior
      : undefined
  const insetAdjustmentKey = isInsetAdjustmentKey(rawInsetAdjustment)
    ? rawInsetAdjustment
    : 'never'
  const rawScrollsToTop: unknown = 'scrollsToTop' in rest ? rest.scrollsToTop : undefined
  const scrollsToTop = typeof rawScrollsToTop === 'boolean' ? rawScrollsToTop : undefined
  const showEmpty = items.length === 0 && Boolean(empty)
  // the table footer follows the header when there are no rows.
  const hasFooter = showEmpty || Boolean(footer)
  const hasHeader = Boolean(header)
  const allowsSelection = Boolean(onSelectItem)
  const observeScroll = Boolean(onScroll || onScrollOffsetChange || edgesEnabled)
  useLayoutEffect(() => {
    const instance = containerRef.current
    if (
      !observeScroll ||
      !instance ||
      instance.container.core.extension('native-table-scroll-reports-v1') !== 1
    )
      return
    const node = instance.node
    __peachCall('observeTableScrollReport', node, handleTableScrollReport)
    return () => __peachCall('observeTableScrollReport', node, null)
  }, [observeScroll, handleTableScrollReport])
  const reportRange = Boolean(onRange)
  const observeRange = windowed || reportRange || Boolean(prefetchItem)
  useLayoutEffect(() => {
    const instance = containerRef.current
    if (
      !observeRange ||
      !instance ||
      instance.container.core.extension('native-table-window-reports-v2') !== 1
    )
      return
    const node = instance.node
    __peachCall('observeTableWindowReport', node, handleTableWindowReport)
    return () => __peachCall('observeTableWindowReport', node, null)
  }, [observeRange, handleTableWindowReport])
  const observeRowFrame = Boolean(onRowFrame)
  const observeViewportLayout = edgesEnabled || Boolean(onViewportLayout)
  const observeContentLayout = edgesEnabled || Boolean(onContentLayout)
  const lookahead =
    prefetchItem && Number.isFinite(prefetchLookahead)
      ? Math.max(0, Math.floor(prefetchLookahead))
      : 0

  const hasRefresh = Boolean(refresh)
  const refreshRefreshing = refresh?.refreshing ?? false
  const refreshOffset = refresh?.offset
  const refreshSpec = useMemo(
    () => (hasRefresh ? { refreshing: refreshRefreshing, offset: refreshOffset } : null),
    [hasRefresh, refreshOffset, refreshRefreshing],
  )

  const specBase = useMemo(
    (): TableListSpec => ({
      keys,
      motion: listMotion,
      selectable: selectableFlags,
      allowsSelection,
      selectedControlled: selectedKey !== undefined,
      selectedKey: selectedKey ?? null,
      navigationSelectionKey,
      estimatedRowHeight: measurement === 'exact' ? 0 : estimatedRowHeight,
      lead: overscan,
      hasHeader,
      hasFooter,
      paddingTop,
      paddingBottom,
      showsVerticalScrollIndicator: showsScrollIndicator,
      bounces,
      directionalLockEnabled,
      scrollEnabled,
      scrollsToTop,
      keyboardDismissMode: KEYBOARD_DISMISS_MODES[keyboardDismissMode ?? 'none'],
      contentInset: combinedInset,
      insetAdjustment: INSET_ADJUSTMENTS[insetAdjustmentKey] ?? 2,
      edgeEffects,
      refresh: refreshSpec,
      scrollOffsetY: scrollOffsetYId !== '0' ? scrollOffsetYId : undefined,
      scrollEventThrottle,
      observeScroll,
      observeRange,
      observeRowFrame,
      observeViewportLayout,
      observeContentLayout,
      reportRange,
      windowed,
      initialIndex,
      initialRowCount,
      pinnedIndices,
      prefetchLookahead: lookahead,
      revision,
      testID,
    }),
    [
      allowsSelection,
      bounces,
      combinedInset,
      directionalLockEnabled,
      edgeEffects,
      estimatedRowHeight,
      measurement,
      hasFooter,
      hasHeader,
      insetAdjustmentKey,
      initialIndex,
      initialRowCount,
      keyboardDismissMode,
      keys,
      listMotion,
      lookahead,
      navigationSelectionKey,
      observeContentLayout,
      observeRange,
      observeRowFrame,
      observeScroll,
      observeViewportLayout,
      overscan,
      paddingBottom,
      paddingTop,
      pinnedIndices,
      refreshSpec,
      reportRange,
      revision,
      scrollEnabled,
      scrollEventThrottle,
      scrollOffsetYId,
      scrollsToTop,
      selectableFlags,
      selectedKey,
      showsScrollIndicator,
      testID,
      windowed,
    ],
  )

  const options = useMemo(() => tableListRecord(specBase, false), [specBase])
  const nativeContainer = useMemo(
    (): NativeContainerSpec => ({
      kind: 'tableList',
      payload: options,
      update: { model, full: () => tableListRecord(specBase, true) },
      onEvent: handleEvent,
    }),
    [specBase, options, model, handleEvent],
  )

  const slotStyle = useMemo<CSSProperties>(
    () =>
      paddingLeft || paddingRight
        ? { ...childWrapperBase, paddingLeft, paddingRight }
        : childWrapperBase,
    [paddingLeft, paddingRight],
  )
  const tableStyle = useMemo<CSSProperties>(
    () => ({
      display: 'flex',
      flex: 1,
      position: 'relative',
      zIndex: 0,
      ...style,
      flexDirection: 'column',
      alignItems: 'stretch',
    }),
    [style],
  )
  return (
    <Box
      ref={containerRef}
      nativeContainer={nativeContainer}
      cssStyle={tableStyle}
      interactionId={interactionId}
      interactionIgnore={interactionIgnore === true || interactionIgnore === 'true'}
    >
      {header ? (
        <Box key="__table_header__" rnStyle={slotStyle}>
          {header}
        </Box>
      ) : null}
      {hasFooter ? (
        <Box key="__table_footer__" rnStyle={slotStyle}>
          {showEmpty ? empty : null}
          {footer}
        </Box>
      ) : null}
      <TableRows
        ref={rowsRef}
        items={items}
        keys={keys}
        render={renderItem}
        style={slotStyle}
        windowed={windowed}
        initialIndex={initialIndex}
        initialCount={initialRowCount}
        pinned={pinnedIndices}
        measureIndices={measureIndices}
        onWindowCommit={onWindowCommit}
      />
    </Box>
  )
}

type TableListSpec = {
  keys: readonly string[]
  selectable: readonly boolean[] | undefined
  motion:
    | {
        flags: number
        mass: number
        stiffness: number
        damping: number
        durationMs: number
      }
    | undefined
  allowsSelection: boolean
  selectedControlled: boolean
  selectedKey: string | null
  navigationSelectionKey: string | undefined
  estimatedRowHeight: number | undefined
  lead: number
  hasHeader: boolean
  hasFooter: boolean
  paddingTop: number
  paddingBottom: number
  showsVerticalScrollIndicator: boolean
  bounces: boolean | undefined
  directionalLockEnabled: boolean | undefined
  scrollEnabled: boolean
  scrollsToTop: boolean | undefined
  keyboardDismissMode: number
  contentInset: { top: number; right: number; bottom: number; left: number }
  insetAdjustment: number
  edgeEffects: Partial<Record<'top' | 'right' | 'bottom' | 'left', string>> | undefined
  refresh: { refreshing: boolean; offset: number | undefined } | null
  scrollOffsetY: string | undefined
  scrollEventThrottle: number | undefined
  observeScroll: boolean
  observeRange: boolean
  observeRowFrame: boolean
  observeViewportLayout: boolean
  observeContentLayout: boolean
  reportRange: boolean
  windowed: boolean
  initialIndex: number
  initialRowCount: number
  pinnedIndices: readonly number[]
  prefetchLookahead: number
  revision: number
  testID: string | undefined
}

// native/core/containers/table_list_record.h reads these in this order
function tableListRecord(spec: TableListSpec, withKeys: boolean) {
  const out = new ContainerRecord(ContainerKind.tableList).flag(withKeys)
  if (withKeys) {
    out.count(spec.keys.length)
    for (const key of spec.keys) out.string(key)
    out.flag(spec.selectable !== undefined)
    if (spec.selectable) {
      out.count(spec.selectable.length)
      for (const selectable of spec.selectable) out.flag(selectable)
    }
  }
  const { motion } = spec
  out.flag(motion !== undefined)
  if (motion)
    out
      .number(motion.flags)
      .number(motion.mass)
      .number(motion.stiffness)
      .number(motion.damping)
      .number(motion.durationMs)
  out
    .flag(spec.allowsSelection)
    .flag(spec.selectedControlled)
    .string(spec.selectedKey)
    .string(spec.navigationSelectionKey)
    .optionalNumber(spec.estimatedRowHeight)
    .optionalNumber(spec.lead)
    .flag(spec.hasHeader)
    .flag(spec.hasFooter)
    .number(spec.paddingTop)
    .number(spec.paddingBottom)
    .optionalFlag(spec.showsVerticalScrollIndicator)
    .optionalFlag(spec.bounces)
    .optionalFlag(spec.directionalLockEnabled)
    .optionalFlag(spec.scrollEnabled)
    .optionalFlag(spec.scrollsToTop)
    .number(spec.keyboardDismissMode)
    .number(spec.contentInset.top)
    .number(spec.contentInset.right)
    .number(spec.contentInset.bottom)
    .number(spec.contentInset.left)
    .number(spec.insetAdjustment)
  const effects = spec.edgeEffects
  out.flag(effects !== undefined)
  if (effects)
    out
      .string(effects.top)
      .string(effects.right)
      .string(effects.bottom)
      .string(effects.left)
  out
    .flag(spec.refresh !== null)
    .flag(spec.refresh?.refreshing)
    .optionalNumber(spec.refresh?.offset)
    .string(spec.scrollOffsetY)
    .optionalNumber(spec.scrollEventThrottle)
    .flag(spec.observeScroll)
    .flag(spec.observeRange)
    .flag(spec.observeRowFrame)
    .flag(spec.reportRange)
    .flag(spec.observeViewportLayout)
    .flag(spec.observeContentLayout)
    .flag(spec.windowed)
    .number(spec.revision)
    .number(spec.initialIndex)
    .number(spec.initialRowCount)
    .number(spec.prefetchLookahead)
    .count(spec.pinnedIndices.length)
  for (const index of spec.pinnedIndices) out.number(index)
  return out.string(spec.testID).bytes()
}
