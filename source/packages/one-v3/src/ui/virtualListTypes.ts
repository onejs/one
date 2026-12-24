import type { CSSProperties } from '../jsx'
import type { ScrollEvent, ScrollProps } from '../platform/Scroll'
import type { Value } from '../platform/values'
import type { ItemEffect } from './itemMotion'
import type { ReactNode, Ref } from 'react'

export type { ItemEffect } from './itemMotion'

type VirtualListRange = { first: number; end: number }
export type VirtualListRowFrame = { x: number; y: number; width: number; height: number }
export type VirtualListPrefetchHint = {
  markdown?: string | readonly string[]
  images?: readonly string[]
  imageSize?: { width: number; height: number }
}
type ScrollToIndexOptions = {
  index: number
  animated?: boolean
  viewPosition?: number
  viewOffset?: number
}

export type VirtualListHandle = {
  scrollTo(options: { y: number; animated?: boolean }): void
  scrollToEnd(options?: { animated?: boolean }): void
  scrollToIndex(options: ScrollToIndexOptions): void
}

export type ListChange = 'prepend' | 'append' | 'insert' | 'move' | 'remove' | 'resize'
export type MotionSource = Exclude<
  Parameters<Value<number>['setSource']>[0],
  Value<number>
>
export type LayoutDriver =
  | MotionSource
  | ((signal: AbortSignal) => {
      progress: Value<number>
      finished: PromiseLike<unknown>
    })
export type ChangeMotion = { layout?: LayoutDriver | null; animate?: ItemEffect }
export type VirtualListMotion = true | Partial<Record<ListChange, ChangeMotion | null>>
export type ItemTransitionProps = {
  layoutKey: string | number | boolean
  anchor?: 'preserve' | 'reveal'
  resize?: ChangeMotion | null
  children: ReactNode
}
export type VirtualListScrollEvent = ScrollEvent & { followingEnd: boolean }

export type VirtualListProps<T> = Pick<
  ScrollProps,
  | 'bounces'
  | 'contentInset'
  | 'directionalLockEnabled'
  | 'edgeEffects'
  | 'keyboardDismissMode'
  | 'onContentLayout'
  | 'onNativeHandle'
  | 'onViewportLayout'
  | 'refresh'
  | 'scrollEventThrottle'
  | 'scrollOffset'
  | 'style'
  | 'data-one-id'
  | 'data-one-ignore'
> & {
  items: readonly T[]
  itemKey: (item: T, index: number) => string | number
  itemType?: (item: T, index: number) => string | number
  renderItem: (item: T, index: number) => ReactNode
  overscan?: number
  initialRowCount?: number
  initialIndex?: number
  followEnd?: boolean | { threshold?: number | string }
  motion?: VirtualListMotion
  pinnedIndices?: readonly number[]
  onRange?: (range: VirtualListRange) => void
  onStartReached?: () => void
  onEndReached?: () => void
  onRowFrame?: (index: number, frame: VirtualListRowFrame) => void
  onSelectItem?: (item: T, index: number) => void
  isItemSelectable?: (item: T, index: number) => boolean
  selectedKey?: string | null
  // the Mac selection table's style: 'sidebar' insets and rounds the selection as a
  // source list does; 'plain' selects whole rows edge to edge
  listStyle?: 'sidebar' | 'plain'
  navigationSelectionKey?: string
  prefetchItem?: (item: T, index: number) => VirtualListPrefetchHint | void
  prefetchLookahead?: number
  header?: ReactNode
  // after the rows in the same content; a following list keeps its end in view
  footer?: ReactNode
  empty?: ReactNode
  contentStyle?: CSSProperties
  ref?: Ref<VirtualListHandle>
  onScroll?: (event: VirtualListScrollEvent) => void
  onScrollOffsetChange?: (offset: number) => void
  'data-testid'?: string
  showsScrollIndicator?: boolean
} & (
    | { measurement: 'exact'; estimatedRowHeight?: number }
    | { measurement?: undefined; estimatedRowHeight: number }
  )
