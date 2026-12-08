import {
  ScrollView,
  type ScrollViewProps,
  type ScrollViewHandle,
  type NativeScrollEvent,
} from '@one/runtime/react-native/scroll-view'
import { View } from '@one/runtime/react-native/View'
import { ListItems } from '@one/runtime/web/react-list'
import VirtualizedLists from '@react-native/virtualized-lists'
import ListMetricsAggregator from '@react-native/virtualized-lists/Lists/ListMetricsAggregator'
import CellRenderer from '@react-native/virtualized-lists/Lists/VirtualizedListCellRenderer'
import {
  PureComponent,
  createElement,
  createRef,
  isValidElement,
  cloneElement,
  type ElementType,
  type ReactElement,
  type ReactNode,
  type Ref,
} from 'react'
import RefreshControl from 'react-native/Libraries/Components/RefreshControl/RefreshControl'
import type {} from '@one/runtime/native/hostCallContract'
import type { PeachInstance } from '@one/runtime/web/react-client'
import type {
  ViewabilityConfig,
  ListViewToken as ViewToken,
} from '@react-native/virtualized-lists'

type Row = { item: unknown; index: number; key: string }
type Viewable = { viewableItems: ViewToken[]; changed: ViewToken[] }
type ViewabilityPair = {
  viewabilityConfig?: ViewabilityConfig
  onViewableItemsChanged: (info: Viewable) => void
}
type Props = ScrollViewProps & {
  data?: unknown
  extraData?: unknown
  getItem: (data: unknown, index: number) => unknown
  getItemCount: (data: unknown) => number
  keyExtractor?: (item: unknown, index: number) => string
  renderItem?: (info: { item: unknown; index: number; separators: unknown }) => ReactNode
  ListItemComponent?: ElementType
  CellRendererComponent?: ElementType
  ItemSeparatorComponent?: ElementType | ReactElement
  ListHeaderComponent?: ElementType | ReactElement
  ListFooterComponent?: ElementType | ReactElement
  ListEmptyComponent?: ElementType | ReactElement
  ListHeaderComponentStyle?: ScrollViewProps['style']
  ListFooterComponentStyle?: ScrollViewProps['style']
  initialNumToRender?: number
  initialScrollIndex?: number
  windowSize?: number
  estimatedItemSize?: number
  followEnd?: boolean
  pinnedIndices?: readonly number[]
  inverted?: boolean
  onRefresh?: () => void | Promise<void>
  refreshing?: boolean
  progressViewOffset?: number
  disableVirtualization?: boolean
  getItemLayout?: (
    data: unknown,
    index: number,
  ) => { length: number; offset: number; index: number }
  onEndReached?: (info: { distanceFromEnd: number }) => void
  onEndReachedThreshold?: number
  onStartReached?: (info: { distanceFromStart: number }) => void
  onStartReachedThreshold?: number
  onViewableItemsChanged?: (info: Viewable) => void
  viewabilityConfig?: ViewabilityConfig
  viewabilityConfigCallbackPairs?: ViewabilityPair[]
  renderScrollComponent?: (
    props: ScrollViewProps,
  ) => ReactElement<{ ref?: Ref<ScrollViewHandle> }>
}
type IndexOptions = {
  index: number
  animated?: boolean
  viewPosition?: number
  viewOffset?: number
}

function component(value: ElementType | ReactElement | undefined): ReactNode {
  return value ? (isValidElement(value) ? value : createElement(value)) : null
}

export default class NativeVirtualizedList extends PureComponent<
  Props,
  { endRequested: boolean }
> {
  state = { endRequested: false }
  private endOptions?: { animated?: boolean }
  private scroll = createRef<ScrollViewHandle>()
  private content = createRef<PeachInstance>()
  private rows: Row[] = []
  private source?: Pick<Props, 'data' | 'getItem' | 'getItemCount' | 'keyExtractor'>
  private cells = new Map<string, { updateSeparatorProps(props: object): void }>()
  private metrics = new ListMetricsAggregator()
  private helpers: {
    helper: InstanceType<typeof VirtualizedLists.ViewabilityHelper>
    callback: ViewabilityPair['onViewableItemsChanged']
  }[]
  private viewport = { width: 0, height: 0 }
  private extent = 0
  private offset = 0
  private sentEnd = -1
  private sentStart = -1
  private initialPositioned = false
  private first = 0
  private end = 0

  constructor(props: Props) {
    super(props)
    const pairs =
      props.viewabilityConfigCallbackPairs ??
      (props.onViewableItemsChanged
        ? [
            {
              viewabilityConfig: props.viewabilityConfig,
              onViewableItemsChanged: props.onViewableItemsChanged,
            },
          ]
        : [])
    this.helpers = pairs.map((pair) => ({
      helper: new VirtualizedLists.ViewabilityHelper(pair.viewabilityConfig),
      callback: pair.onViewableItemsChanged,
    }))
  }
  componentWillUnmount() {
    for (const { helper } of this.helpers) helper.dispose()
  }
  componentDidUpdate(previous: Props) {
    if (previous.data !== this.props.data) {
      this.sentEnd = this.sentStart = -1
      for (const { helper } of this.helpers) helper.resetViewableIndices()
      this.updateViewability()
    }
  }
  private key = (item: unknown, index: number) =>
    (this.props.keyExtractor ?? VirtualizedLists.keyExtractor)(item, index)
  private frame(index: number) {
    return __peachCall('listItemFrame', this.content.current!.node, index)
  }
  scrollToOffset = ({ offset, animated }: { offset: number; animated?: boolean }) => {
    if (this.state.endRequested) this.setState({ endRequested: false })
    this.scroll.current?.scrollTo(
      this.props.horizontal ? { x: offset, animated } : { y: offset, animated },
    )
  }
  scrollToIndex = ({
    index,
    animated,
    viewPosition = 0,
    viewOffset = 0,
  }: IndexOptions) => {
    if (
      !Number.isInteger(index) ||
      index < 0 ||
      index >= this.props.getItemCount(this.props.data)
    )
      throw new Error('scrollToIndex index is outside the list')
    if (process.env.VXRN_PLATFORM === 'ios' && !this.props.renderScrollComponent) {
      if (!this.content.current || !this.scroll.current) return
      if (this.state.endRequested) this.setState({ endRequested: false })
      __peachCall(
        'scrollListToIndex',
        this.content.current.node,
        index,
        viewPosition,
        viewOffset,
        animated === false ? 0 : 1,
        0,
      )
      return
    }
    const frame = this.frame(index),
      horizontal = this.props.horizontal === true
    const length = horizontal ? frame.width : frame.height
    const viewport = horizontal ? this.viewport.width : this.viewport.height
    this.scrollToOffset({
      offset: Math.max(
        0,
        (horizontal ? frame.x : frame.y) -
          viewPosition * (viewport - length) -
          viewOffset,
      ),
      animated,
    })
  }
  scrollToItem = ({
    item,
    ...options
  }: Omit<IndexOptions, 'index'> & { item: unknown }) => {
    const index = this.rows.findIndex((row) => row.item === item)
    if (index >= 0) this.scrollToIndex({ ...options, index })
  }
  scrollToEnd = (options?: { animated?: boolean }) => {
    if (!this.rows.length) {
      this.scroll.current?.scrollToEnd(options)
      return
    }
    this.endOptions = options
    this.setState({ endRequested: true }, () => this.scroll.current?.scrollToEnd(options))
  }
  flashScrollIndicators = () => this.scroll.current?.flashScrollIndicators()
  getScrollRef = () => this.scroll.current
  getScrollResponder = () => this.scroll.current
  getScrollableNode = () => this.scroll.current?.getScrollableNode() ?? null
  recordInteraction = () => {
    for (const { helper } of this.helpers) helper.recordInteraction()
    this.updateViewability()
  }
  __getListMetrics = () => this.metrics
  private updateViewability() {
    const length = this.props.horizontal ? this.viewport.width : this.viewport.height
    if (!length || !this.content.current) return
    const props = {
      ...this.props,
      data: this.props.data,
      getItemLayout: (_data: unknown, index: number) => {
        const frame = this.frame(index)
        return {
          index,
          length: this.props.horizontal ? frame.width : frame.height,
          offset: this.props.horizontal ? frame.x : frame.y,
        }
      },
    }
    for (const { helper, callback } of this.helpers)
      helper.onUpdate(
        props,
        this.offset,
        length,
        this.metrics,
        (index, isViewable) => ({
          index,
          item: this.props.getItem(this.props.data, index),
          key: this.key(this.props.getItem(this.props.data, index), index),
          isViewable,
        }),
        callback,
        { first: this.first, last: Math.max(this.first, this.end - 1) },
      )
  }
  private edges() {
    const viewport = this.props.horizontal ? this.viewport.width : this.viewport.height
    if (!viewport || !this.extent) return
    const end = this.extent - viewport - this.offset
    if (end <= (this.props.onEndReachedThreshold ?? 2) * viewport) {
      if (this.sentEnd !== this.extent) {
        this.sentEnd = this.extent
        this.props.onEndReached?.({ distanceFromEnd: end })
      }
    } else this.sentEnd = -1
    if (this.offset <= (this.props.onStartReachedThreshold ?? 2) * viewport) {
      if (this.sentStart !== this.extent) {
        this.sentStart = this.extent
        this.props.onStartReached?.({ distanceFromStart: this.offset })
      }
    } else this.sentStart = -1
  }
  private onScroll = (event: { nativeEvent: NativeScrollEvent; target: unknown }) => {
    this.offset = this.props.horizontal
      ? event.nativeEvent.contentOffset.x
      : event.nativeEvent.contentOffset.y
    if (this.state.endRequested && this.content.current && this.rows.length) {
      const viewport = this.props.horizontal ? this.viewport.width : this.viewport.height
      let measured = this.end === this.rows.length
      for (let index = this.first; measured && index < this.end; ++index)
        measured = this.frame(index).measured
      if (measured && Math.abs(this.extent - viewport - this.offset) <= 1)
        this.setState({ endRequested: false })
    }
    this.updateViewability()
    this.edges()
    this.props.onScroll?.(event)
  }
  private positionInitial() {
    if (
      this.initialPositioned ||
      !this.content.current ||
      !this.scroll.current ||
      !this.props.initialScrollIndex
    )
      return
    const frame = this.frame(this.props.initialScrollIndex)
    const node = this.scroll.current.getNativeScrollRef()?.node
    if (node === undefined) return
    this.initialPositioned = true
    __peachCall(
      'setScrollOffset',
      node,
      this.props.horizontal ? frame.x : 0,
      this.props.horizontal ? 0 : frame.y,
      1,
    )
  }
  private cachedRenderRow?: (row: Row) => ReactNode
  private renderRowDeps?: {
    renderItem: Props['renderItem']
    ListItemComponent: Props['ListItemComponent']
    CellRendererComponent: Props['CellRendererComponent']
    ItemSeparatorComponent: Props['ItemSeparatorComponent']
    extraData: unknown
    horizontal: boolean
    inverted: boolean | undefined
    separatorCount: number
  }
  private renderRowForProps(props: Props): (row: Row) => ReactNode {
    const separatorCount = props.ItemSeparatorComponent ? this.rows.length : 0
    const horizontal = props.horizontal ?? false
    const prev = this.renderRowDeps
    if (
      this.cachedRenderRow &&
      prev &&
      prev.renderItem === props.renderItem &&
      prev.ListItemComponent === props.ListItemComponent &&
      prev.CellRendererComponent === props.CellRendererComponent &&
      prev.ItemSeparatorComponent === props.ItemSeparatorComponent &&
      Object.is(prev.extraData, props.extraData) &&
      prev.horizontal === horizontal &&
      prev.inverted === props.inverted &&
      prev.separatorCount === separatorCount
    ) {
      return this.cachedRenderRow
    }
    this.renderRowDeps = {
      renderItem: props.renderItem,
      ListItemComponent: props.ListItemComponent,
      CellRendererComponent: props.CellRendererComponent,
      ItemSeparatorComponent: props.ItemSeparatorComponent,
      extraData: props.extraData,
      horizontal,
      inverted: props.inverted,
      separatorCount,
    }
    this.cachedRenderRow = (row: Row) => this.renderRow(row)
    return this.cachedRenderRow
  }
  private renderRow = (row: Row) =>
    createElement(CellRenderer, {
      cellKey: row.key,
      item: row.item,
      index: row.index,
      ref: (cell: { updateSeparatorProps(props: object): void } | null) => {
        if (cell) this.cells.set(row.key, cell)
        else this.cells.delete(row.key)
      },
      prevCellKey: this.rows[row.index - 1]?.key,
      horizontal: this.props.horizontal,
      inversionStyle: this.inversion(),
      renderItem: this.props.renderItem,
      ListItemComponent: this.props.ListItemComponent,
      CellRendererComponent: this.props.CellRendererComponent,
      ItemSeparatorComponent:
        row.index < this.rows.length - 1 ? this.props.ItemSeparatorComponent : undefined,
      onUnmount: (key: string) => {
        this.cells.delete(key)
        this.metrics.notifyCellUnmounted(key)
      },
      onUpdateSeparators: (keys: (string | undefined)[], props: object) => {
        for (const key of keys) if (key) this.cells.get(key)?.updateSeparatorProps(props)
      },
    })
  private inversion() {
    return this.props.inverted
      ? { transform: [this.props.horizontal ? { scaleX: -1 } : { scaleY: -1 }] }
      : undefined
  }
  render() {
    const props = this.props
    if (
      props.windowSize !== undefined &&
      (!Number.isFinite(props.windowSize) || props.windowSize <= 0)
    )
      throw new Error('windowSize must be positive')
    if (
      !this.source ||
      this.source.data !== props.data ||
      this.source.getItem !== props.getItem ||
      this.source.getItemCount !== props.getItemCount ||
      this.source.keyExtractor !== props.keyExtractor
    ) {
      this.source = props
      this.rows = Array.from({ length: props.getItemCount(props.data) }, (_, index) => {
        const item = props.getItem(props.data, index)
        return { item, index, key: this.key(item, index) }
      })
    }
    const inversion = this.inversion()
    const children = (
      <>
        {props.ListHeaderComponent && (
          <View style={[inversion, props.ListHeaderComponentStyle]}>
            {component(props.ListHeaderComponent)}
          </View>
        )}
        {this.rows.length ? (
          <ListItems
            data={this.rows}
            keyExtractor={(row) => row.key}
            renderItem={this.renderRowForProps(props)}
            estimate={
              props.getItemLayout?.(props.data, 0).length ?? props.estimatedItemSize ?? 50
            }
            followEnd={props.followEnd}
            pinnedIndices={props.pinnedIndices}
            lead={
              props.windowSize === undefined
                ? 2
                : Math.min(8, Math.max(0, (props.windowSize - 1) / 2))
            }
            initialCount={
              props.disableVirtualization
                ? this.rows.length
                : (props.initialNumToRender ?? 10)
            }
            initialIndex={props.initialScrollIndex ?? 0}
            retainInitialCount={
              props.initialScrollIndex ? 0 : (props.initialNumToRender ?? 10)
            }
            contentRef={this.content}
            windowed={!props.disableVirtualization}
            onRange={(event) => {
              this.first = event.first
              this.end = event.end
            }}
            onRowFrame={
              this.helpers.length
                ? (index) => {
                    const frame = this.frame(index),
                      row = this.rows[index]
                    if (!row) return
                    this.metrics.notifyCellLayout({
                      cellIndex: index,
                      cellKey: row.key,
                      orientation: { horizontal: props.horizontal === true, rtl: false },
                      layout: frame,
                    })
                    this.updateViewability()
                  }
                : undefined
            }
          />
        ) : (
          component(props.ListEmptyComponent)
        )}
        {props.ListFooterComponent && (
          <View style={[inversion, props.ListFooterComponentStyle]}>
            {component(props.ListFooterComponent)}
          </View>
        )}
      </>
    )
    const scroll: ScrollViewProps = {
      ...props,
      maintainVisibleContentPosition: undefined,
      children,
      style: [inversion, props.style],
      onLayout: (event) => {
        this.viewport = event.nativeEvent.layout
        this.positionInitial()
        this.updateViewability()
        this.edges()
        props.onLayout?.(event)
      },
      onContentSizeChange: (width, height) => {
        this.extent = props.horizontal ? width : height
        this.metrics.notifyListContentLayout({
          orientation: { horizontal: props.horizontal === true, rtl: false },
          layout: { width, height },
        })
        this.positionInitial()
        this.edges()
        if (this.state.endRequested) this.scroll.current?.scrollToEnd(this.endOptions)
        props.onContentSizeChange?.(width, height)
      },
      onScroll:
        props.onScroll ||
        this.state.endRequested ||
        props.onEndReached ||
        props.onStartReached ||
        this.helpers.length
          ? this.onScroll
          : undefined,
      onScrollBeginDrag:
        this.state.endRequested || this.helpers.length || props.onScrollBeginDrag
          ? (event) => {
              if (this.state.endRequested) this.setState({ endRequested: false })
              this.recordInteraction()
              props.onScrollBeginDrag?.(event)
            }
          : undefined,
    }
    if (props.renderScrollComponent)
      return cloneElement(props.renderScrollComponent(scroll), { ref: this.scroll })
    if (props.onRefresh) {
      if (typeof props.refreshing !== 'boolean')
        throw new Error('refreshing must be a boolean when onRefresh is provided')
      scroll.refreshControl ??= createElement(RefreshControl, {
        refreshing: props.refreshing,
        onRefresh: props.onRefresh,
        progressViewOffset: props.progressViewOffset,
      })
    }
    return createElement(ScrollView, { ...scroll, ref: this.scroll })
  }
}
