import {
  createElement as h,
  memo,
  startTransition,
  useCallback,
  useContext,
  useInsertionEffect,
  useMemo,
  useLayoutEffect,
  useState,
  type Context,
  type ReactNode,
  type Ref,
} from 'react'
import { createRowPool } from '../globals/row-pool'
import { style, type StyleEntry } from './client'
import {
  AccessibilityFlag,
  type ListProps as CoreListProps,
  type PeachFrameEvent,
  type PeachListRangeEvent,
  type PeachListProjectionEvent,
} from './coreContract'
import {
  CoreContext,
  ListContent,
  ListRow,
  ScrollView,
  runWithDiscreteEventPriority,
  type ListContentProps,
  type ListRowProps,
  type ScrollViewProps,
  type PeachInstance,
} from './react-client'

export type ListProps<T> = Omit<ScrollViewProps, 'children'> & {
  data: readonly T[]
  keyExtractor: (item: T, index: number) => string | number
  itemType?: (item: T, index: number) => string | number
  renderItem: (item: T, index: number) => ReactNode
  estimate: number
  lead?: number
  followEnd?: boolean
  pinnedIndices?: readonly number[]
  initialCount?: number
  rowStyle?: readonly StyleEntry[]
}

const CONTENT = [style.number('flexShrink', 0)]
const ACCESSIBILITY = { container: 1 }
const NO_PINS: readonly number[] = []
const PLAN_ONLY = 0x80000000

type Model<T> = {
  data: readonly T[]
  keyExtractor: (item: T, index: number) => string | number
  length: number
  numeric: boolean
  keys?: string[]
  positions?: Map<string, number>
  next: number
  props: {
    keys: Uint32Array
    estimate: number
    lead: number
    followEnd: boolean
  }
}

type MountedState = {
  ids: Uint32Array
  keys?: string[]
  numeric: boolean
  rows: readonly number[]
  first: number
  end: number
  anchorTop: number
}

function parseCanonicalUint(s: string): number {
  const len = s.length
  if (len === 0 || len > 10) return -1
  const c0 = s.charCodeAt(0)
  if (c0 === 48) return len === 1 ? 0 : -1
  if (c0 < 49 || c0 > 57) return -1
  let n = c0 - 48
  for (let i = 1; i < len; i++) {
    const c = s.charCodeAt(i)
    if (c < 48 || c > 57) return -1
    n = n * 10 + (c - 48)
  }
  return n <= 0x3fffffff ? n : -1
}

function keyAt<T>(model: Model<T>, index: number): string | undefined {
  if (index < 0 || index >= model.length) return undefined
  return model.numeric ? String(model.props.keys[index]! - 1) : model.keys![index]
}

function mountedKeyAt(mounted: MountedState, index: number): string | undefined {
  if (index < 0 || index >= mounted.ids.length) return undefined
  return mounted.numeric ? String(mounted.ids[index]! - 1) : mounted.keys![index]
}

function lookupNumericPositions(
  ids: Uint32Array,
  wantedKeys: Iterable<string>,
): Map<string, number> {
  const result = new Map<string, number>()
  const wantedIds = new Map<number, string>()
  for (const key of wantedKeys) {
    const num = parseCanonicalUint(key)
    if (num >= 0) wantedIds.set(num + 1, key)
  }
  let remaining = wantedIds.size
  if (remaining === 0) return result
  for (let i = 0; i < ids.length; i++) {
    const key = wantedIds.get(ids[i]!)
    if (key !== undefined) {
      result.set(key, i)
      if (--remaining === 0) break
    }
  }
  return result
}

function listModel<T>(
  data: readonly T[],
  keyExtractor: (item: T, index: number) => string | number,
  estimate: number,
  lead: number,
  followEnd: boolean,
  previous?: Model<T>,
): Model<T> {
  const n = data.length
  const sameProps = (prev: Model<T>) => {
    const props = prev.props
    return {
      ...prev,
      data,
      keyExtractor,
      props:
        estimate === props.estimate &&
        lead === props.lead &&
        followEnd === props.followEnd
          ? props
          : { keys: props.keys, estimate, lead, followEnd },
    }
  }
  if (!previous || previous.numeric) {
    const maxLimit = Math.min(0x3fffffff, Math.max(n * 4, 65536))
    let firstNum = -1
    if (n > 0) {
      const raw0 = keyExtractor(data[0]!, 0)
      firstNum =
        typeof raw0 === 'number'
          ? raw0 >= 0 && raw0 < maxLimit && (raw0 | 0) === raw0
            ? raw0
            : -1
          : parseCanonicalUint(raw0)
      if (firstNum >= maxLimit) firstNum = -1
    }
    if (n === 0 || firstNum >= 0) {
      const ids = new Uint32Array(n)
      let seen = new Uint32Array(
        Math.max(16, (Math.min(maxLimit, Math.max(n * 2, 1024)) + 31) >>> 5),
      )
      let maxNum = 0
      let ok = true
      for (let i = 0; i < n; i++) {
        let num: number
        if (i === 0) {
          num = firstNum
        } else {
          const raw = keyExtractor(data[i]!, i)
          if (typeof raw === 'number') {
            if (raw < 0 || raw >= maxLimit || (raw | 0) !== raw) {
              ok = false
              break
            }
            num = raw
          } else {
            num = parseCanonicalUint(raw)
            if (num < 0 || num >= maxLimit) {
              ok = false
              break
            }
          }
        }
        const word = num >>> 5
        if (word >= seen.length) {
          let nextLen = seen.length
          while (word >= nextLen) nextLen <<= 1
          const grown = new Uint32Array(nextLen)
          grown.set(seen)
          seen = grown
        }
        const bit = 1 << (num & 31)
        if (seen[word]! & bit)
          throw new Error(`duplicate list key ${keyExtractor(data[i]!, i)}`)
        seen[word]! |= bit
        ids[i] = num + 1
        if (num > maxNum) maxNum = num
      }
      if (ok) {
        if (previous && previous.numeric && previous.props.keys.length === n) {
          const prevIds = previous.props.keys
          let same = true
          for (let i = 0; i < n; i++) {
            if (ids[i] !== prevIds[i]) {
              same = false
              break
            }
          }
          if (same) return sameProps(previous)
        }
        return {
          data,
          keyExtractor,
          length: n,
          numeric: true,
          next: Math.max(previous?.next ?? 0, maxNum + 1),
          props: { keys: ids, estimate, lead, followEnd },
        }
      }
    }
  }
  const keys = new Array<string>(n)
  const prevKeys = previous && !previous.numeric ? previous.keys! : undefined
  let sameKeys = prevKeys !== undefined && prevKeys.length === n
  for (let i = 0; i < n; i++) {
    const key = String(keyExtractor(data[i]!, i))
    keys[i] = key
    if (sameKeys && key !== prevKeys![i]) sameKeys = false
  }
  if (sameKeys) {
    return sameProps(previous!)
  }
  const positions = new Map<string, number>()
  const ids = new Uint32Array(n)
  let next = previous?.next ?? n
  if (!previous) {
    for (let i = 0; i < n; i++) {
      const key = keys[i]!
      positions.set(key, i)
      if (positions.size === i) throw new Error(`duplicate list key ${key}`)
      ids[i] = i + 1
    }
  } else if (previous.numeric) {
    const prevIds = new Set(previous.props.keys)
    for (let i = 0; i < n; i++) {
      const key = keys[i]!
      positions.set(key, i)
      if (positions.size === i) throw new Error(`duplicate list key ${key}`)
      const num = parseCanonicalUint(key)
      ids[i] = num >= 0 && prevIds.has(num + 1) ? num + 1 : ++next
    }
  } else {
    const prevPositions = previous.positions!
    const prevIds = previous.props.keys
    // keep string-keyed row ids compact across filter/data swaps so native diffing stays on dense tables
    let compactUsed: Uint32Array | undefined
    let compactMax = 0
    if (next + n > Math.max(n * 2, 4096)) {
      let prevMax = 0
      for (let i = 0; i < prevIds.length; i++) {
        const id = prevIds[i]!
        if (id > prevMax) prevMax = id
      }
      if (prevMax <= Math.max(n, prevIds.length, 4096) * 4) {
        compactMax = prevMax
        compactUsed = new Uint32Array((prevMax >>> 5) + 1)
        for (let i = 0; i < prevIds.length; i++) {
          const id = prevIds[i]!
          compactUsed[id >>> 5]! |= 1 << (id & 31)
        }
      }
    }
    let fresh = 1
    let maxAssigned = 0
    for (let i = 0; i < n; i++) {
      const key = keys[i]!
      positions.set(key, i)
      if (positions.size === i) throw new Error(`duplicate list key ${key}`)
      const at = prevPositions.get(key)
      let id: number
      if (at !== undefined) {
        id = prevIds[at]!
      } else if (compactUsed) {
        while (
          fresh <= compactMax &&
          (compactUsed[fresh >>> 5]! & (1 << (fresh & 31))) !== 0
        )
          fresh++
        id = fresh++
      } else {
        id = ++next
      }
      ids[i] = id
      if (id > maxAssigned) maxAssigned = id
    }
    if (compactUsed) next = maxAssigned
  }
  return {
    data,
    keyExtractor,
    length: keys.length,
    numeric: false,
    keys,
    positions,
    next,
    props: { keys: ids, estimate, lead, followEnd },
  }
}

export function List<T>({
  data,
  keyExtractor,
  itemType,
  renderItem,
  estimate,
  lead,
  followEnd,
  pinnedIndices,
  initialCount,
  rowStyle,
  ...scroll
}: ListProps<T>) {
  return h(
    ScrollView,
    scroll,
    h(ListItems<T>, {
      data,
      keyExtractor,
      itemType,
      renderItem,
      estimate,
      lead,
      followEnd,
      pinnedIndices,
      initialCount,
      rowStyle,
    }),
  )
}

type ItemsProps<T> = Pick<
  ListProps<T>,
  | 'data'
  | 'keyExtractor'
  | 'itemType'
  | 'renderItem'
  | 'estimate'
  | 'lead'
  | 'followEnd'
  | 'pinnedIndices'
  | 'initialCount'
  | 'rowStyle'
> & {
  onWindowCommit?: (indices: readonly number[]) => void
  measureIndices?: readonly number[]
  contentRef?: Ref<PeachInstance>
  nativeContainer?: ListContentProps['nativeContainer']
  initialIndex?: number
  retainInitialCount?: number
  prefetchLookahead?: number
  onPrefetch?: (indices: readonly number[]) => void
  onRange?: (event: PeachListRangeEvent) => void
  onRowFrame?: (index: number, event: PeachFrameEvent) => void
  windowed?: boolean
  motion?: CoreListProps['motion']
  followThreshold?: CoreListProps['followThreshold']
  rowContext?: Context<string | null>
  onChildListProjection?: (
    event: PeachListProjectionEvent,
    host: PeachInstance,
    release?: () => void,
  ) => void
  retainExits?: boolean
  anchorTop?: number
}

function useListModel<T>({
  data,
  keyExtractor,
  estimate,
  lead = 2,
  followEnd = false,
  pinnedIndices = NO_PINS,
  initialCount = 0,
  initialIndex = 0,
  retainInitialCount = 0,
  retainExits,
  anchorTop = 0,
}: ItemsProps<T>) {
  if (!Number.isInteger(initialCount) || initialCount < 0)
    throw new Error('initialCount must be a nonnegative integer')
  if (!Number.isInteger(initialIndex) || initialIndex < 0)
    throw new Error('initialIndex must be a nonnegative integer')
  const [current, setCurrent] = useState(() =>
    listModel(data, keyExtractor, estimate, lead, followEnd),
  )
  let model = current
  if (
    data !== current.data ||
    keyExtractor !== current.keyExtractor ||
    estimate !== current.props.estimate ||
    lead !== current.props.lead ||
    followEnd !== current.props.followEnd
  ) {
    model = listModel(data, keyExtractor, estimate, lead, followEnd, current)
    setCurrent(model)
  }
  const pinned = useMemo(() => {
    const indices = new Set<number>()
    for (let index = 0; index < Math.min(model.length, retainInitialCount); ++index)
      indices.add(index)
    for (const index of pinnedIndices) {
      if (!Number.isInteger(index) || index < 0)
        throw new Error('invalid pinned list index')
      if (index < model.length) indices.add(index)
    }
    return indices
  }, [model.length, pinnedIndices, retainInitialCount])
  const [mounted, setMounted] = useState<MountedState>(() => {
    const rows = new Set(pinned)
    const first = Math.min(initialIndex, model.length)
    const end = Math.min(model.length, first + initialCount)
    for (let index = first; index < end; ++index) rows.add(index)
    const indices: readonly number[] = [...rows].sort((a, b) => a - b)
    return {
      ids: model.props.keys,
      keys: model.keys,
      numeric: model.numeric,
      rows: indices,
      first,
      end,
      anchorTop,
    }
  })
  const [removed, setRemoved] = useState(new Map<string, { item: T; index: number }>())
  if (!retainExits && removed.size) setRemoved(new Map())
  if (retainExits && current.props.keys !== model.props.keys) {
    const wanted: string[] = []
    for (let index = mounted.first; index < mounted.end; index++) {
      const key = mountedKeyAt(mounted, index)
      if (key !== undefined && !removed.has(key)) wanted.push(key)
    }
    if (wanted.length) {
      const nextPos = model.numeric
        ? lookupNumericPositions(model.props.keys, wanted)
        : model.positions!
      const prevPos = current.numeric
        ? lookupNumericPositions(current.props.keys, wanted)
        : current.positions!
      let exiting = removed
      for (const key of wanted) {
        if (nextPos.has(key)) continue
        const oldIndex = prevPos.get(key)
        if (oldIndex === undefined) continue
        if (exiting === removed) exiting = new Map(removed)
        exiting.set(key, { item: current.data[oldIndex]!, index: oldIndex })
      }
      if (exiting !== removed) setRemoved(exiting)
    }
  }
  return { model, pinned, mounted, setMounted, removed, setRemoved }
}

export function ListItems<T>(props: ItemsProps<T>) {
  return h(ListWindow<T>, { ...props, ...useListModel(props) })
}

const PlainWindowRow = memo(function PlainWindowRow<T>({
  item,
  index,
  pinned,
  rowKey,
  renderItem,
  rowStyle,
  rowContext,
}: {
  item: T
  index: number
  pinned: boolean
  rowKey: string
  renderItem(item: T, index: number): ReactNode
  rowStyle?: readonly StyleEntry[]
  rowContext?: Context<string | null>
}) {
  const child = renderItem(item, index)
  return h<ListRowProps>(
    ListRow,
    {
      listIndex: index + (pinned ? 0x80000000 : 0),
      listKey: rowKey,
      style: rowStyle,
    },
    rowContext ? h(rowContext, { value: rowKey }, child) : child,
  )
})

const WindowRow = memo(function WindowRow<T>({
  item,
  index,
  pinned,
  rowKey,
  renderItem,
  rowStyle,
  rowContext,
  onRowFrame,
  exiting,
}: {
  item: T
  index: number
  pinned: boolean
  rowKey: string
  // memo erases the generic; listwindow pairs each item with its renderer.
  renderItem(item: T, index: number): ReactNode
  rowStyle?: readonly StyleEntry[]
  rowContext?: Context<string | null>
  onRowFrame?: (index: number, event: PeachFrameEvent) => void
  exiting?: boolean
}) {
  const onFrame = useMemo(
    () => (onRowFrame ? (event: PeachFrameEvent) => onRowFrame(index, event) : undefined),
    [index, onRowFrame],
  )
  const child = renderItem(item, index)
  return h<ListRowProps>(
    ListRow,
    {
      listIndex: index + (exiting ? 0x40000000 : pinned ? 0x80000000 : 0),
      listKey: rowKey,
      style: rowStyle,
      onFrame: exiting ? undefined : onFrame,
      focusInert: Boolean(exiting),
      accessibility: exiting ? { flags: AccessibilityFlag.hidden } : undefined,
    },
    rowContext ? h(rowContext, { value: rowKey }, child) : child,
  )
})

function ListWindow<T>({
  model,
  pinned,
  mounted,
  setMounted,
  removed,
  setRemoved,
  itemType,
  renderItem,
  rowStyle,
  onRowFrame,
  contentRef,
  measureIndices,
  onWindowCommit,
  nativeContainer,
  prefetchLookahead = 0,
  onPrefetch,
  onRange,
  windowed = true,
  initialCount = 0,
  initialIndex = 0,
  motion,
  followThreshold,
  rowContext,
  onChildListProjection,
  retainExits,
  anchorTop = 0,
}: ItemsProps<T> & ReturnType<typeof useListModel<T>>) {
  const core = useContext(CoreContext)
  const listProps = useMemo(
    () => ({
      ...model.props,
      motion,
      followThreshold,
      window: windowed
        ? {
            pinned: [...pinned].sort((a, b) => a - b),
            prefetchLookahead:
              Math.floor(Math.min(model.length, Math.max(0, prefetchLookahead))) || 0,
            reserve: process.env.VXRN_PLATFORM === 'ios',
          }
        : undefined,
    }),
    [
      model.props,
      model.length,
      motion,
      followThreshold,
      pinned,
      prefetchLookahead,
      windowed,
    ],
  )
  const onListRange = useCallback(
    (event: PeachListRangeEvent) => {
      const planOnly = (event.sequence & PLAN_ONLY) !== 0
      let plan
      if (windowed && core) {
        if (!core.listPlan) throw new Error('the scene list host must provide row plans')
        plan = core.listPlan(event.node, event.sequence & ~PLAN_ONLY)
      }
      if (plan?.prefetch) onPrefetch?.(plan.prefetch)
      if (!planOnly) onRange?.(event)
      const publish = (rows?: readonly number[]) => {
        setMounted((current) => {
          const first = event.visibleFirst
          const end = event.visibleEnd
          if (
            !rows &&
            first === current.first &&
            end === current.end &&
            current.anchorTop === anchorTop
          )
            return current
          return {
            ids: rows ? model.props.keys : current.ids,
            keys: rows ? model.keys : current.keys,
            numeric: rows ? model.numeric : current.numeric,
            rows: rows ?? current.rows,
            first,
            end,
            anchorTop,
          }
        })
        if (rows && retainExits)
          setRemoved((current) => {
            if (!current.size) return current
            const pos = model.numeric
              ? lookupNumericPositions(model.props.keys, current.keys())
              : model.positions!
            let next = current
            for (const key of current.keys()) {
              if (!pos.has(key)) continue
              if (next === current) next = new Map(current)
              next.delete(key)
            }
            return next
          })
      }
      const { urgent, rows } = plan ?? {}
      if (urgent) runWithDiscreteEventPriority(() => publish(urgent), false)
      if (rows) startTransition(() => publish(rows))
      if (!urgent && !rows && !planOnly) publish()
    },
    [
      anchorTop,
      core,
      model,
      onPrefetch,
      onRange,
      retainExits,
      setMounted,
      setRemoved,
      windowed,
    ],
  )
  let indices = mounted.rows
  let removedPos: Map<string, number> | undefined
  if (windowed && mounted.ids !== model.props.keys) {
    const { first, end } = mounted
    const prevLen = mounted.ids.length
    // the first batch may have ended before the requested row was available
    const reseed = first === prevLen
    const span = reseed ? Math.min(model.length, initialCount) : end - first
    const resetTop = anchorTop !== mounted.anchorTop
    const atTop = !reseed && first === 0 && !model.props.followEnd
    let positions: Map<string, number>
    if (model.numeric) {
      const wanted: string[] = []
      for (const previous of indices) {
        const k = mountedKeyAt(mounted, previous)
        if (k !== undefined) wanted.push(k)
      }
      if (!resetTop) {
        for (let old = first; old < end; old++) {
          const k = mountedKeyAt(mounted, old)
          if (k !== undefined) wanted.push(k)
        }
      }
      for (const key of removed.keys()) wanted.push(key)
      positions = lookupNumericPositions(model.props.keys, wanted)
      removedPos = positions
    } else {
      positions = model.positions!
    }
    // fill one full visible window around the new anchor before native layout measures
    // this update, and keep only previously mounted rows that stay near that window
    let anchor = -1
    let anchorShift: number | null = null
    if (!resetTop) {
      for (let old = first; old < end; old++) {
        const index = positions.get(mountedKeyAt(mounted, old)!)
        if (index !== undefined) {
          anchor = index
          anchorShift = index - old
          break
        }
      }
    }
    const maxStart = Math.max(0, model.length - span)
    let winStart: number
    if (resetTop || atTop) {
      winStart = 0
    } else if (model.props.followEnd && end === prevLen) {
      winStart = maxStart
    } else if (reseed || anchor >= 0) {
      winStart = Math.min(reseed ? initialIndex : anchor, maxStart)
    } else {
      let fallback = -1
      for (const previous of indices) {
        if (previous < end) continue
        const index = positions.get(mountedKeyAt(mounted, previous)!)
        if (index !== undefined) {
          fallback = Math.max(0, Math.min(index - (previous - first), maxStart))
          break
        }
      }
      if (fallback < 0) {
        for (let i = indices.length - 1; i >= 0; i--) {
          const previous = indices[i]!
          if (previous >= first) continue
          const index = positions.get(mountedKeyAt(mounted, previous)!)
          if (index !== undefined) {
            fallback = Math.max(0, Math.min(index - (previous - first), maxStart))
            break
          }
        }
      }
      winStart = fallback >= 0 ? fallback : 0
    }
    const winEnd = Math.min(model.length, winStart + span)
    const keepStart = Math.max(0, winStart - span)
    const keepEnd = Math.min(model.length, winEnd + span)
    const oldKeepStart = Math.max(0, first - span)
    const oldKeepEnd = Math.min(prevLen, end + span)
    const lengthShift = model.length - prevLen
    const anchorKeepStart =
      atTop && !resetTop && anchor >= 0 ? Math.max(0, anchor - span) : -1
    const anchorKeepEnd =
      anchorKeepStart >= 0 ? Math.min(model.length, anchor + 2 * span) : -1
    const remapped = new Set<number>(pinned)
    for (let index = winStart; index < winEnd; index++) remapped.add(index)
    for (const previous of indices) {
      const index = positions.get(mountedKeyAt(mounted, previous)!)
      if (index === undefined) continue
      const near =
        (index >= keepStart && index < keepEnd) ||
        (anchorKeepStart >= 0 && index >= anchorKeepStart && index < anchorKeepEnd)
      // preserve rows native retention intentionally kept far from the previous viewport
      // when an append/prepend/local edit leaves them in place instead of scattering them
      const retainedFar =
        !resetTop &&
        (previous < oldKeepStart || previous >= oldKeepEnd) &&
        (index === previous ||
          (anchorShift !== null && index - previous === anchorShift) ||
          index - previous === lengthShift)
      if (near || retainedFar) remapped.add(index)
    }
    for (const key of removed.keys()) {
      const index = positions.get(key)
      if (index !== undefined) remapped.add(index)
    }
    indices = [...remapped].sort((a, b) => a - b)
  }
  const planned = indices
  useLayoutEffect(() => {
    onWindowCommit?.(planned)
  }, [planned, onWindowCommit])
  if (measureIndices?.length)
    indices = [...new Set([...indices, ...measureIndices])].sort((a, b) => a - b)
  const [rowPool] = useState(createRowPool)
  const recycledPlan =
    itemType && !motion && !retainExits && windowed
      ? rowPool.plan(
          indices,
          (index) => keyAt(model, index),
          (index) => {
            const raw = itemType(model.data[index]!, index)
            return `${typeof raw}:${raw}`
          },
          (index) => pinned.has(index),
        )
      : undefined
  const nextPool = recycledPlan?.next
  useInsertionEffect(() => {
    rowPool.commit(nextPool)
  }, [rowPool, nextPool])
  const rows: ReactNode[] = []
  const plainRow = !onRowFrame
  const entries = recycledPlan
    ? recycledPlan.rows
    : (() => {
        const list: Array<{ slot: string; key: string; index: number }> = []
        const count = windowed ? indices.length : model.length
        for (let row = 0; row < count; row++) {
          const index = windowed ? indices[row]! : row
          const key = keyAt(model, index)
          if (key !== undefined) list.push({ slot: key, key, index })
        }
        return list
      })()
  for (let row = 0; row < entries.length; row++) {
    const { slot, key, index } = entries[row]!
    rows.push(
      plainRow
        ? h(PlainWindowRow, {
            key: slot,
            rowKey: key,
            item: model.data[index]!,
            index,
            pinned: pinned.has(index),
            renderItem,
            rowStyle,
            rowContext,
          })
        : h(WindowRow, {
            key: slot,
            rowKey: key,
            item: model.data[index]!,
            index,
            pinned: pinned.has(index),
            renderItem,
            rowStyle,
            rowContext,
            onRowFrame,
          }),
    )
  }
  if (retainExits && removed.size) {
    const activeRemoved =
      removedPos ??
      (model.numeric
        ? lookupNumericPositions(model.props.keys, removed.keys())
        : model.positions!)
    for (const [key, retired] of removed) {
      if (activeRemoved.has(key)) continue
      rows.push(
        h(WindowRow, {
          key,
          rowKey: key,
          item: retired.item,
          index: retired.index,
          pinned: false,
          renderItem,
          rowStyle,
          rowContext,
          exiting: true,
        }),
      )
    }
  }
  const handleChildProjection = useCallback(
    (event: PeachListProjectionEvent, row: PeachInstance) => {
      if (!onChildListProjection) return
      const key = row.props.listKey
      const exiting =
        row.props.listIndex !== undefined && (row.props.listIndex & 0x40000000) !== 0
      const release =
        exiting && key !== undefined
          ? () =>
              setRemoved((current) => {
                if (!current.has(key)) return current
                const next = new Map(current)
                next.delete(key)
                return next
              })
          : undefined
      onChildListProjection(event, row, release)
    },
    [onChildListProjection, setRemoved],
  )
  return h(
    ListContent,
    {
      ref: contentRef,
      nativeContainer,
      list: listProps,
      style: CONTENT,
      accessibility: ACCESSIBILITY,
      onListRange,
      onChildListProjection: onChildListProjection ? handleChildProjection : undefined,
    },
    rows,
  )
}
