import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { observeDeviceMetrics } from '@one/runtime/native/style-viewport'
import { MouseEvent } from '@one/runtime/web/dom-events'
import {
  flushSyncWork,
  runWithDiscreteEventPriority,
  type PeachInstance,
} from '@one/runtime/web/react-client'
import { ListItems } from '@one/runtime/web/react-list'
import {
  useCallback,
  useImperativeHandle,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react'
import { observeNativeFontLoads } from '../platform/fonts/createNativeFonts'
import { Scroll, type ScrollEvent, type ScrollHandle } from '../platform/Scroll.ios'
import { ExactList, type ExactListPlatform, type MeasuredListProps } from './exactList'
import { ListRowProjection, RowKeyContext } from './itemProjection'
import { ItemTransition } from './ItemTransition'
import { edgeDistances, followEndContent, useListEdges } from './listEdges'
import {
  createListProjectionManager,
  nativeListMotion,
  type ListProjectionManager,
} from './nativeListMotion'
import { NativeTableList } from './nativeTableList'
import { changeMotion, followThreshold } from './virtualListPolicy'
import type { VirtualListPrefetchHint, VirtualListProps } from './virtualListTypes'
import type {} from '@one/runtime/native/hostCallContract'
import type { PeachFrameEvent, PeachListRangeEvent } from '@one/runtime/web/coreContract'

declare global {
  function __peachCall(op: 'markdownPrefetch', source: string, streaming: number): void
  function __peachCall(
    op: 'imagePrefetch',
    urls: readonly string[],
    width: number,
    height: number,
  ): void
}

export type {
  VirtualListHandle,
  VirtualListMotion,
  VirtualListPrefetchHint,
  VirtualListProps,
} from './virtualListTypes'

const viewportStyle = { flex: 1 }
const nativeScrollListOverscan = 0.75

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

const exactPlatform: ExactListPlatform = {
  backgroundBatch: 4,
  seekBatch: 12,
  observeFonts(changed) {
    let { contentSizeCategory, fontScale } = __peachCall('deviceMetrics')
    const metrics = observeDeviceMetrics((next) => {
      if (
        next.contentSizeCategory === contentSizeCategory &&
        next.fontScale === fontScale
      )
        return
      contentSizeCategory = next.contentSizeCategory
      fontScale = next.fontScale
      changed()
    })
    const fonts = observeNativeFontLoads(changed)
    return () => {
      metrics()
      fonts()
    }
  },
}

function NativeVirtualList<T>(props: VirtualListProps<T>) {
  if (props.measurement === 'exact')
    return <ExactList {...props} Host={NativeListHost} platform={exactPlatform} />
  return <NativeListHost {...props} />
}

function NativeListHost<T>(props: MeasuredListProps<T>) {
  if (process.env.VXRN_PLATFORM === 'ios' && props.onSelectItem) {
    return <NativeTableList {...props} />
  }
  const macTable = process.env.VXRN_PLATFORM === 'macos' && !!props.onSelectItem
  return (
    <ScrollVirtualList
      key={macTable ? 'table' : 'scroll'}
      {...props}
      macTable={macTable}
    />
  )
}

export const VirtualList = Object.assign(NativeVirtualList, { ItemTransition })

function ScrollVirtualList<T>({
  items,
  itemKey,
  itemType,
  renderItem,
  estimatedRowHeight = 0,
  measurement,
  measureIndices,
  onWindowCommit,
  overscan,
  initialRowCount = 10,
  followEnd,
  motion,
  initialIndex,
  pinnedIndices,
  onRange,
  onRowFrame,
  onStartReached,
  onEndReached,
  onSelectItem,
  isItemSelectable,
  selectedKey,
  listStyle = 'sidebar',
  prefetchItem,
  prefetchLookahead = 6,
  header,
  footer,
  empty,
  contentStyle,
  ref,
  onScroll,
  onScrollOffsetChange,
  onViewportLayout,
  onContentLayout,
  contentInset,
  'data-testid': testID,
  showsScrollIndicator = true,
  style,
  scrollEventThrottle = 16,
  macTable,
  ...scrollProps
}: MeasuredListProps<T> & { macTable: boolean }) {
  const scroll = useRef<ScrollHandle>(null)
  const content = useRef<PeachInstance>(null)
  const [topAnchor, setTopAnchor] = useState(0)
  const [projections] = useState(createListProjectionManager)
  useLayoutEffect(() => {
    projections.sync(motion)
  })
  const handleChildProjection = useCallback(
    (
      event: Parameters<ListProjectionManager['handle']>[0],
      node: PeachInstance,
      release?: () => void,
    ) => projections.handle(event, node, release),
    [projections],
  )
  const handleWindowCommit = useCallback(
    (indices: readonly number[]) => {
      projections.commit(content.current)
      onWindowCommit?.(indices)
    },
    [projections, onWindowCommit],
  )
  useLayoutEffect(() => () => projections.close(), [projections])
  const listMotion = useMemo(() => nativeListMotion(motion), [motion])
  const threshold = useMemo(() => followThreshold(followEnd, 1), [followEnd])
  const hasItems = items.length > 0 || !!listMotion || !!threshold
  const viewportHeight = useRef(0)
  const contentHeight = useRef(0)
  const pendingScrollToIndex = useRef<{
    index: number
    animated: boolean
    viewPosition: number
    viewOffset: number
  } | null>(null)
  const layout = useRef({ count: items.length, inset: contentInset })
  useLayoutEffect(() => {
    layout.current = { count: items.length, inset: contentInset }
  }, [contentInset, items.length])
  // handlers handed to the scroll view and the list keep one identity for the
  // list's life and read the latest callbacks and rows here, so a parent
  // render (a streamed row, a fresh inline handler) re-binds no listener.
  // events arrive after commit, when these already hold that render's values.
  const observeEdges = Boolean(onStartReached || onEndReached)
  const latest = useRef({
    onRange,
    onRowFrame,
    onScroll,
    onScrollOffsetChange,
    onViewportLayout,
    onContentLayout,
    watchEdges: observeEdges,
  })
  useLayoutEffect(() => {
    latest.current = {
      onRange,
      onRowFrame,
      onScroll,
      onScrollOffsetChange,
      onViewportLayout,
      onContentLayout,
      // an edge can rearm while its callback is temporarily disabled.
      watchEdges: latest.current.watchEdges || observeEdges,
    }
  })
  const prefetchSource = useRef({ items, prefetchItem })
  useLayoutEffect(() => {
    prefetchSource.current = { items, prefetchItem }
  })
  const reachEdges = useListEdges({ onStartReached, onEndReached }, items.length)
  const offset = useRef<number>(null)
  // rows that land move the end without a scroll, so a layout change checks the
  // edges too. before the first scroll the list rests where it starts.
  const checkEdges = useCallback(() => {
    const { inset } = layout.current
    const viewport = viewportHeight.current
    const start = -(inset?.top ?? 0)
    if (!viewport || !contentHeight.current) return
    const y =
      offset.current ??
      (followEnd
        ? Math.max(start, contentHeight.current + (inset?.bottom ?? 0) - viewport)
        : start)
    reachEdges(
      edgeDistances(
        {
          offset: { x: 0, y },
          viewport: { width: 0, height: viewport },
          content: { width: 0, height: contentHeight.current },
        },
        inset,
      ),
    )
  }, [followEnd, reachEdges])

  const prefetchRows = useCallback((indices: readonly number[]) => {
    const { items, prefetchItem } = prefetchSource.current
    // the native range can name rows a shrinking list has already dropped
    if (prefetchItem)
      for (const index of indices)
        if (index < items.length) dispatchPrefetchHint(prefetchItem(items[index]!, index))
  }, [])

  const resolvedInitialIndex =
    initialIndex ?? (followEnd ? Math.max(0, items.length - initialRowCount) : 0)

  const handleRange = useCallback(
    (range: PeachListRangeEvent) => latest.current.onRange?.(range),
    [],
  )
  const handleRowFrame = useCallback((index: number, event: PeachFrameEvent) => {
    latest.current.onRowFrame?.(index, event.frame)
  }, [])
  const applyScrollToIndex = useCallback(
    (index: number, animated: boolean, viewPosition: number, viewOffset: number) => {
      const { count, inset } = layout.current
      if (!content.current || index < 0 || index >= count) return
      const viewport = viewportHeight.current
      if (viewport <= 0 || contentHeight.current <= 0) {
        pendingScrollToIndex.current = { index, animated, viewPosition, viewOffset }
        return
      }
      pendingScrollToIndex.current = null
      const frame = __peachCall('listItemFrame', content.current.node, index)
      const minOffset = -(inset?.top ?? 0)
      const maxOffset = Math.max(
        minOffset,
        contentHeight.current - viewport + (inset?.bottom ?? 0),
      )
      const target =
        frame.y -
        (inset?.top ?? 0) -
        viewPosition * (viewport - frame.height) -
        viewOffset
      scroll.current?.scrollTo({
        x: 0,
        y: Math.max(minOffset, Math.min(target, maxOffset)),
        animated,
      })
    },
    [],
  )
  const handleViewportLayout = useCallback(
    (size: ScrollEvent['viewport']) => {
      viewportHeight.current = size.height
      if (pendingScrollToIndex.current) {
        const { index, animated, viewPosition, viewOffset } = pendingScrollToIndex.current
        applyScrollToIndex(index, animated, viewPosition, viewOffset)
      }
      if (latest.current.watchEdges) checkEdges()
      latest.current.onViewportLayout?.(size)
    },
    [applyScrollToIndex, checkEdges],
  )
  const handleContentLayout = useCallback(
    (size: ScrollEvent['viewport']) => {
      contentHeight.current = size.height
      if (pendingScrollToIndex.current) {
        const { index, animated, viewPosition, viewOffset } = pendingScrollToIndex.current
        applyScrollToIndex(index, animated, viewPosition, viewOffset)
      }
      if (latest.current.watchEdges) checkEdges()
      latest.current.onContentLayout?.(size)
    },
    [applyScrollToIndex, checkEdges],
  )
  const handleScrollEvent = useCallback(
    (event: ScrollEvent) => {
      if (event.phase === 'scroll') {
        offset.current = event.offset.y
        if (latest.current.watchEdges) checkEdges()
        latest.current.onScrollOffsetChange?.(event.offset.y)
      }
      latest.current.onScroll?.({
        ...event,
        followingEnd: 'followingEnd' in event && event.followingEnd === true,
      })
    },
    [checkEdges],
  )
  useImperativeHandle(
    ref,
    () => ({
      scrollTo: ({ y, animated }) => {
        if (
          y <= 0 &&
          animated === false &&
          (offset.current === null || offset.current > 0)
        )
          setTopAnchor((count) => count + 1)
        scroll.current?.scrollTo({ x: 0, y, animated })
      },
      scrollToEnd: (options) => scroll.current?.scrollToEnd(options),
      scrollToIndex({ index, animated = true, viewPosition = 0, viewOffset = 0 }) {
        const { count, inset } = layout.current
        if (!Number.isInteger(index) || index < 0 || index >= count)
          throw new RangeError('list index is outside the list')
        if (!content.current) return
        if (process.env.VXRN_PLATFORM === 'ios') {
          __peachCall(
            'scrollListToIndex',
            content.current.node,
            index,
            viewPosition,
            viewOffset,
            Number(animated),
            1,
          )
          return
        }
        applyScrollToIndex(index, animated, viewPosition, viewOffset)
      },
    }),
    [applyScrollToIndex],
  )
  const renderSelectableItem = useCallback(
    (item: T, index: number) => {
      const contentNode = renderItem(item, index)
      if (!onSelectItem) return contentNode
      const selectable = isItemSelectable ? isItemSelectable(item, index) : true
      const selected = selectedKey != null && selectedKey === String(itemKey(item, index))
      return (
        <div
          data-selected={selected ? '' : undefined}
          aria-selected={selectable ? selected : undefined}
          onClick={selectable ? () => onSelectItem(item, index) : undefined}
        >
          {contentNode}
        </div>
      )
    },
    [isItemSelectable, itemKey, onSelectItem, renderItem, selectedKey],
  )
  const tableRows = useMemo(
    () =>
      macTable
        ? items.map((item, index) => ({
            key: String(itemKey(item, index)),
            selectable: isItemSelectable?.(item, index) ?? true,
          }))
        : undefined,
    [isItemSelectable, itemKey, items, macTable],
  )
  const tableAnimated = Boolean(
    listMotion?.some((entry) => entry.source || entry.observe),
  )
  const tableRecord = useMemo(() => {
    if (!tableRows) return undefined
    const options = () =>
      new ContainerRecord(ContainerKind.macTableList)
        .number(measurement === 'exact' ? 0 : estimatedRowHeight)
        .flag(listStyle === 'plain')
        .flag(selectedKey !== undefined)
        .string(selectedKey)
        .flag(tableAnimated)
    return {
      payload: options().bytes(),
      update: {
        model: tableRows,
        full: () => {
          const record = options().count(tableRows.length)
          for (const row of tableRows) record.string(row.key).flag(row.selectable)
          return record.bytes()
        },
      },
    }
  }, [estimatedRowHeight, listStyle, measurement, selectedKey, tableAnimated, tableRows])
  return (
    <Scroll
      {...scrollProps}
      ref={scroll}
      style={style ? { ...viewportStyle, ...style } : viewportStyle}
      data-testid={testID}
      contentStyle={followEnd ? { ...followEndContent, ...contentStyle } : contentStyle}
      contentInset={contentInset}
      scrollEventThrottle={scrollEventThrottle}
      startsAtEnd={Boolean(followEnd)}
      showsVerticalScrollIndicator={showsScrollIndicator}
      onViewportLayout={handleViewportLayout}
      onContentLayout={handleContentLayout}
      onScroll={
        onScroll || onScrollOffsetChange || observeEdges ? handleScrollEvent : undefined
      }
    >
      {header}
      {hasItems ? (
        <ListRowProjection value={projections.row}>
          <ListItems
            data={items}
            keyExtractor={itemKey}
            itemType={itemType}
            renderItem={onSelectItem && !macTable ? renderSelectableItem : renderItem}
            nativeContainer={
              tableRecord
                ? {
                    kind: 'macTableList',
                    ...tableRecord,
                    onEvent({ event, payload }) {
                      const { index, key, target: targetNode } = payload
                      if (
                        event === 'select' &&
                        typeof index === 'number' &&
                        Number.isInteger(index) &&
                        index >= 0 &&
                        index < items.length
                      ) {
                        const item = items[index]!
                        if (String(itemKey(item, index)) === key) {
                          runWithDiscreteEventPriority(() => onSelectItem?.(item, index))
                          flushSyncWork()
                        }
                      } else if (
                        event === 'doubleClick' &&
                        typeof targetNode === 'number'
                      ) {
                        const target = content.current?.container.nodes.get(targetNode)
                        runWithDiscreteEventPriority(() =>
                          target?.dispatchEvent(
                            new MouseEvent('dblclick', { bubbles: true, detail: 2 }),
                          ),
                        )
                      }
                    },
                  }
                : undefined
            }
            measureIndices={measureIndices}
            onWindowCommit={handleWindowCommit}
            estimate={measurement === 'exact' ? 0 : estimatedRowHeight}
            lead={overscan ?? nativeScrollListOverscan}
            initialCount={initialRowCount}
            initialIndex={resolvedInitialIndex}
            followEnd={Boolean(followEnd)}
            followThreshold={threshold}
            motion={listMotion}
            rowContext={RowKeyContext}
            onChildListProjection={handleChildProjection}
            retainExits={Boolean(changeMotion(motion, 'remove'))}
            pinnedIndices={pinnedIndices}
            contentRef={content}
            anchorTop={topAnchor}
            onRange={onRange ? handleRange : undefined}
            prefetchLookahead={prefetchItem ? prefetchLookahead : 0}
            onPrefetch={prefetchItem ? prefetchRows : undefined}
            onRowFrame={onRowFrame ? handleRowFrame : undefined}
          />
        </ListRowProjection>
      ) : null}
      {items.length === 0 ? empty : null}
      {footer}
    </Scroll>
  )
}
