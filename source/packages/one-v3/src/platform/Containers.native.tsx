import {
  Children,
  isValidElement,
  use,
  useContext,
  useMemo,
  useRef,
  useState,
  type ElementRef,
  type ReactNode,
} from 'react'
import { SkinContext } from '../skin/context'
import { Skinned, type SkinnedState } from '../skin/Skinned'
import { canvasColorModes, type CanvasProps, type CanvasSize } from './canvas'
import { recordCanvas } from './canvasRecording.native'
import { InsideContainer, assertOneNativeChildren } from './containerChildren.native'
import { useControlled } from './controlled'
import {
  hStackAlignments,
  vStackAlignments,
  zStackAlignments,
  type ButtonProps,
  type EnvironmentProps,
  type FormProps,
  type GlassEffectProps,
  type HStackProps,
  type LabeledContentProps,
  type SectionProps,
  type SlotProps,
  type SpacerProps,
  type VStackProps,
  type ZStackProps,
} from './generated/containerTypes'
import { Image, Label, Text } from './generated/Controls.native'
import {
  glassEffects,
  glassEffectShapes,
  type OneNativeStyle,
} from './generated/controlTypes'
import {
  dispatchSDKEvent,
  swiftStyleNative,
  validSDKEventValue,
} from './generated/swiftStyleNative.native'
import { assertSwiftUIValue } from './generated/swiftui'
import {
  viewSlotArguments,
  viewSlotAvailability,
  viewSlotEvents,
} from './generated/viewSlots'
import {
  gridAlignments,
  gridHorizontalAlignments,
  gridVerticalAlignments,
  gridItems,
  gridSpacing,
  type GridProps,
  type GridRowProps,
  type LazyHGridProps,
  type LazyVGridProps,
} from './gridTypes'
import {
  swipeActionsEdges,
  type ControlGroupProps,
  type DisclosureGroupProps,
  type DividerProps,
  type GroupProps,
  type GroupBoxProps,
  type ViewThatFitsProps,
  viewThatFitsAxes,
  type GlassEffectContainerProps,
  type GeometryProxy,
  type GeometryReaderProps,
  timelineCadences,
  type TimelineViewContext,
  type TimelineViewProps,
  type LinkProps,
  type OverlayContentProps,
  type OverlayProps,
  type ViewSlotProps,
  type SwipeActionsActionsProps,
  type SwipeActionsProps,
} from './groupTypes'
import { labeledContentProps } from './labeledContent'
import {
  lazyHStackAlignments,
  lazyVStackAlignments,
  scrollViewAxes,
  unitPoints,
  type LazyHStackProps,
  type LazyVStackProps,
  type ListProps,
  type OutlineGroupProps,
  type TableProps,
  type TableSort,
  tableSortDirections,
  type ScrollViewProps,
  type ScrollViewProxy,
  type ScrollViewReaderProps,
  type UnitPoint,
} from './listTypes'
import { NavigationStack } from './NavigationStack.native'
import { Pager } from './Pager.native'
import NativeButton from './specs/OneNativeButtonNativeComponent.native'
import NativeCanvas from './specs/OneNativeCanvasNativeComponent.native'
import NativeContainerSlot from './specs/OneNativeContainerSlotNativeComponent.native'
import NativeControlGroup from './specs/OneNativeControlGroupNativeComponent.native'
import NativeDisclosureGroup from './specs/OneNativeDisclosureGroupNativeComponent.native'
import NativeDivider from './specs/OneNativeDividerNativeComponent.native'
import NativeForm from './specs/OneNativeFormNativeComponent.native'
import NativeGeometryReader from './specs/OneNativeGeometryReaderNativeComponent.native'
import NativeGlassEffectContainer from './specs/OneNativeGlassEffectContainerNativeComponent.native'
import NativeGlass from './specs/OneNativeGlassNativeComponent.native'
import NativeGrid from './specs/OneNativeGridNativeComponent.native'
import NativeGridRow from './specs/OneNativeGridRowNativeComponent.native'
import NativeGroupBox from './specs/OneNativeGroupBoxNativeComponent.native'
import NativeGroup from './specs/OneNativeGroupNativeComponent.native'
import NativeHStack from './specs/OneNativeHStackNativeComponent.native'
import NativeLabeledContent from './specs/OneNativeLabeledContentNativeComponent.native'
import NativeLazyHGrid from './specs/OneNativeLazyHGridNativeComponent.native'
import NativeLazyHStack from './specs/OneNativeLazyHStackNativeComponent.native'
import NativeLazyVGrid from './specs/OneNativeLazyVGridNativeComponent.native'
import NativeLazyVStack from './specs/OneNativeLazyVStackNativeComponent.native'
import NativeLink from './specs/OneNativeLinkNativeComponent.native'
import NativeList from './specs/OneNativeListNativeComponent.native'
import NativeOutlineGroup from './specs/OneNativeOutlineGroupNativeComponent.native'
import NativeOutlineRow from './specs/OneNativeOutlineRowNativeComponent.native'
import NativeOverlayContent from './specs/OneNativeOverlayContentNativeComponent.native'
import NativeOverlay from './specs/OneNativeOverlayNativeComponent.native'
import NativeScrollView from './specs/OneNativeScrollViewNativeComponent.native'
import NativeScrollViewReader, {
  Commands as ScrollViewReaderCommands,
} from './specs/OneNativeScrollViewReaderNativeComponent.native'
import NativeSection from './specs/OneNativeSectionNativeComponent.native'
import NativeSpacer from './specs/OneNativeSpacerNativeComponent.native'
import NativeSwipeActionsActions from './specs/OneNativeSwipeActionsActionsNativeComponent.native'
import NativeSwipeActions from './specs/OneNativeSwipeActionsNativeComponent.native'
import NativeTableCell from './specs/OneNativeTableCellNativeComponent.native'
import NativeTable from './specs/OneNativeTableNativeComponent.native'
import NativeTimelineView from './specs/OneNativeTimelineViewNativeComponent.native'
import NativeViewThatFits from './specs/OneNativeViewThatFitsNativeComponent.native'
import NativeVStack from './specs/OneNativeVStackNativeComponent.native'
import NativeZStack from './specs/OneNativeZStackNativeComponent.native'
import { flattenSwiftStyle, swiftSystemVersion } from './swiftUIRuntime.native'
import { TabView } from './TabView.native'
import { viewportStyle } from './viewportStyle.native'
import type { CSSProperties } from '../jsx'
import type { StyleProp, ViewStyle } from 'react-native'

// the shared container child rules live in one module so the navigation stack can use
// them without importing this file back.
export { InsideContainer, assertOneNativeChildren }

const containers =
  'Swift.HStack, Swift.VStack, Swift.ZStack, Swift.Form, Swift.Section, Swift.GlassEffect, Swift.GroupBox, Swift.ViewThatFits, Swift.GlassEffectContainer, Swift.List, Swift.ScrollView, Swift.LazyVStack, Swift.LazyHStack, Swift.LazyVGrid, Swift.LazyHGrid, Swift.Grid, Swift.GridRow, Swift.ControlGroup, Swift.DisclosureGroup, Swift.Link, Swift.Group, Swift.Overlay, Swift.SwipeActions, Swift.NavigationStack, Swift.Toolbar, or Swift.ToolbarItem'

function nativeEnvironmentProps({
  colorScheme,
  dynamicTypeSize,
  controlSize,
  locale,
  tint,
  isEnabled,
}: EnvironmentProps) {
  const iosVersion = swiftSystemVersion()
  if (colorScheme)
    assertSwiftUIValue('iOS.Form.colorScheme', 'ColorScheme', colorScheme, iosVersion)
  if (dynamicTypeSize)
    assertSwiftUIValue(
      'iOS.Form.dynamicTypeSize',
      'DynamicTypeSize',
      dynamicTypeSize,
      iosVersion,
    )
  if (controlSize)
    assertSwiftUIValue('iOS.Form.controlSize', 'ControlSize', controlSize, iosVersion)
  if (locale !== undefined && (typeof locale !== 'string' || !locale.trim()))
    throw new Error('Swift.Form locale must be a non-empty identifier')
  return {
    colorScheme: colorScheme ?? '',
    dynamicTypeSize: dynamicTypeSize ?? '',
    controlSize: controlSize ?? '',
    locale: locale ?? '',
    tint,
    isEnabled: isEnabled === undefined ? '' : isEnabled ? 'enabled' : 'disabled',
  }
}

// these all take the box they are given instead of reporting an ideal height,
// so a measured parent reads zero for one and renders nothing at all.
function greedyContainer(children: ReactNode) {
  for (const child of Children.toArray(children)) {
    if (!isValidElement(child)) continue
    const name =
      child.type === Form
        ? 'Swift.Form'
        : child.type === List
          ? 'Swift.List'
          : child.type === ScrollView
            ? 'Swift.ScrollView'
            : child.type === TabView
              ? 'Swift.TabView'
              : child.type === Pager
                ? 'Swift.Pager'
                : child.type === NavigationStack
                  ? 'Swift.NavigationStack'
                  : null
    if (name) return name
  }
  return null
}

function assertNoGreedyContainer(children: ReactNode, owner: string) {
  const name = greedyContainer(children)
  if (name) throw new Error(`${name} cannot be a child of ${owner}; give it its own box`)
}

// a standalone overlay or view slot measures its content unless its style sets a
// height, so content that takes its box gets that height to fill. composed, the
// enclosing swiftui view proposes the box.
function useAssertGreedyContentBounded(
  children: ReactNode,
  style: StyleProp<ViewStyle>,
  owner: string,
) {
  const name = greedyContainer(children)
  if (!name) return
  const height = flattenSwiftStyle(style)?.height
  if ((height == null || height === 'auto') && !use(InsideContainer))
    throw new Error(
      `${name} inside ${owner} fills the ${owner}'s box; give the ${owner} a style height`,
    )
}

// every One Native view takes swiftStyle: the converted style and the SDK events its
// modifiers raise travel with the same pair of props.
export function swiftStyleProps(swiftStyle: OneNativeStyle | undefined) {
  return {
    swiftStyle: swiftStyleNative(swiftStyle),
    onNativeSDKEvent: ({
      nativeEvent,
    }: {
      nativeEvent: { name: string; value: string }
    }) => dispatchSDKEvent(swiftStyle, nativeEvent.name, nativeEvent.value),
  }
}

// a stack takes SwiftUI's arguments: the alignment of its own alignment type and, while
// spacing is unset, the system spacing.
function stackProps(
  name: string,
  alignments: readonly string[],
  alignment: string,
  spacing: number | undefined,
  children: ReactNode,
) {
  if (!alignments.includes(alignment))
    throw new Error(`${name} alignment must be one of ${alignments.join(', ')}`)
  if (spacing !== undefined && (!Number.isFinite(spacing) || spacing < 0))
    throw new Error(`${name} spacing must be a non-negative number`)
  assertNoGreedyContainer(children, name)
  assertOneNativeChildren(children, name)
  // a negative spacing is how the host hears it is unset
  return { alignment, spacing: spacing ?? -1 }
}

export function HStack({
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: HStackProps) {
  return (
    <NativeHStack
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      {...stackProps('Swift.HStack', hStackAlignments, alignment, spacing, children)}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeHStack>
  )
}

export function VStack({
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: VStackProps) {
  return (
    <NativeVStack
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      {...stackProps('Swift.VStack', vStackAlignments, alignment, spacing, children)}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeVStack>
  )
}

export function ZStack({
  alignment = 'center',
  children,
  style,
  swiftStyle,
  ...props
}: ZStackProps) {
  if (!zStackAlignments.includes(alignment))
    throw new Error(
      `Swift.ZStack alignment must be one of ${zStackAlignments.join(', ')}`,
    )
  assertNoGreedyContainer(children, 'Swift.ZStack')
  assertOneNativeChildren(children, 'Swift.ZStack')
  return (
    <NativeZStack
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeZStack>
  )
}

export function Spacer({ minLength = 0, style, swiftStyle, ...props }: SpacerProps) {
  const inside = useContext(InsideContainer)
  if (!Number.isFinite(minLength) || minLength < 0)
    throw new Error('Swift.Spacer minLength must be a non-negative number')
  return (
    <NativeSpacer
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={inside ? style : [{ minWidth: minLength, minHeight: minLength }, style]}
      minLength={minLength}
    />
  )
}

const formSizings = ['fill', 'content'] as const

export function Form({
  children,
  style,
  sizing = 'fill',
  colorScheme,
  dynamicTypeSize,
  controlSize,
  locale,
  tint,
  isEnabled,
  swiftStyle,
  ...props
}: FormProps) {
  if (!formSizings.includes(sizing))
    throw new Error(`Swift.Form sizing must be one of ${formSizings.join(', ')}`)
  assertOneNativeChildren(children, 'Swift.Form')
  return (
    // sizing is structural: a remount keeps a fill form from inheriting a content
    // height Yoga pinned, and a content form from inheriting a fill box.
    <NativeForm
      key={sizing}
      {...props}
      {...nativeEnvironmentProps({
        colorScheme,
        dynamicTypeSize,
        controlSize,
        locale,
        tint,
        isEnabled,
      })}
      sizing={sizing}
      {...swiftStyleProps(swiftStyle)}
      style={
        sizing === 'content' ? [{ alignSelf: 'stretch' }, style] : [{ flex: 1 }, style]
      }
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeForm>
  )
}

export function Section({
  title = '',
  footer = '',
  children,
  swiftStyle,
  style,
  ...props
}: SectionProps) {
  if (typeof title !== 'string' || typeof footer !== 'string')
    throw new Error('Swift.Section title and footer must be strings')
  assertOneNativeChildren(children, 'Swift.Section')
  return (
    <NativeSection
      {...props}
      style={[{ flex: 1 }, style]}
      title={title}
      footer={footer}
      {...swiftStyleProps(swiftStyle)}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeSection>
  )
}

export function List({
  listStyle = 'automatic',
  children,
  selection,
  onSelectionChange,
  swiftStyle,
  style,
  ...props
}: ListProps) {
  assertSwiftUIValue('iOS.List.listStyle', 'ListStyle', listStyle, swiftSystemVersion())
  if (
    selection !== undefined &&
    (!Array.isArray(selection) ||
      selection.some((value) => typeof value !== 'string') ||
      new Set(selection).size !== selection.length)
  )
    throw new Error('Swift.List selection must contain unique string tags')
  assertOneNativeChildren(children, 'Swift.List')
  return (
    <NativeList
      {...props}
      style={viewportStyle(style)}
      listStyle={listStyle}
      selection={JSON.stringify(selection ?? [])}
      selectionIsControlled={selection !== undefined}
      {...swiftStyleProps(swiftStyle)}
      onNativeListSelectionChange={({ nativeEvent }) => {
        const next: unknown = JSON.parse(nativeEvent.selection)
        if (
          !Array.isArray(next) ||
          next.some((value) => typeof value !== 'string') ||
          new Set(next).size !== next.length
        )
          throw new Error('Swift.List received an invalid native selection')
        onSelectionChange?.(next)
      }}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeList>
  )
}

type OutlineNode = { id: string; children: OutlineNode[] | null }

// the tree as native's node shape plus each node's row content, in tree order.
function outlineRows<Item extends object>(
  data: readonly Item[],
  idKey: keyof Item | 'id',
  childrenKey: keyof Item,
  row: (item: Item) => ReactNode,
  seen: Set<string>,
  rows: { id: string; content: ReactNode }[],
): OutlineNode[] {
  return data.map((item) => {
    const raw: unknown = Reflect.get(item, idKey)
    if (typeof raw !== 'string' && typeof raw !== 'number')
      throw new Error(
        `Swift.OutlineGroup item ids must be strings or numbers; ${String(idKey)} is ${typeof raw}`,
      )
    const id = String(raw)
    if (seen.has(id))
      throw new Error(`Swift.OutlineGroup item id ${id} appears twice in the tree`)
    seen.add(id)
    const content = row(item)
    assertOneNativeChildren(content, 'Swift.OutlineGroup')
    rows.push({ id, content })
    const next = item[childrenKey]
    if (next === undefined || next === null) return { id, children: null }
    if (!Array.isArray(next))
      throw new Error(
        `Swift.OutlineGroup ${String(childrenKey)} must be an array of items or null`,
      )
    return { id, children: outlineRows(next, idKey, childrenKey, row, seen, rows) }
  })
}

// SwiftUI builds each row from its node, so native owns the disclosure state and the
// row content stays React's: every node's closure result mounts as a row native finds
// by id. place it in a Swift.List, Form or Section, where SwiftUI draws the disclosure rows.
export function OutlineGroup<Item extends object>({
  data,
  idKey,
  childrenKey,
  children,
  style,
  swiftStyle,
  ...props
}: OutlineGroupProps<Item>) {
  if (typeof children !== 'function')
    throw new Error(
      'Swift.OutlineGroup takes a render function of its item; pass (item) => content',
    )
  if (!Array.isArray(data))
    throw new Error('Swift.OutlineGroup data must be an array of items')
  if (childrenKey === undefined)
    throw new Error(
      "Swift.OutlineGroup needs childrenKey, the property holding each item's child items",
    )
  const rows: { id: string; content: ReactNode }[] = []
  const tree = outlineRows(data, idKey ?? 'id', childrenKey, children, new Set(), rows)
  return (
    <NativeOutlineGroup
      {...props}
      {...swiftStyleProps(swiftStyle)}
      tree={JSON.stringify(tree)}
      style={[{ alignSelf: 'stretch' }, style]}
    >
      {rows.map((row) => (
        <NativeOutlineRow key={row.id} rowId={row.id}>
          <InsideContainer value={true}>{row.content}</InsideContainer>
        </NativeOutlineRow>
      ))}
    </NativeOutlineGroup>
  )
}

// SwiftUI's Canvas: React records the renderer's GraphicsContext calls and native replays
// them. the renderer runs once native reports the canvas size, so the first frame is blank.
export function Canvas({
  children,
  opaque = false,
  colorMode = 'nonLinear',
  rendersAsynchronously = false,
  style,
  swiftStyle,
  ...props
}: CanvasProps) {
  const [size, setSize] = useState<CanvasSize | null>(null)
  const ops = useMemo(
    () =>
      size === null || typeof children !== 'function'
        ? '[]'
        : recordCanvas(children, size),
    [children, size],
  )
  if (typeof children !== 'function')
    throw new Error(
      'Swift.Canvas takes a render function of the context and size; pass (context, size) => void',
    )
  if (typeof opaque !== 'boolean' || typeof rendersAsynchronously !== 'boolean')
    throw new Error('Swift.Canvas opaque and rendersAsynchronously must be booleans')
  if (!canvasColorModes.includes(colorMode))
    throw new Error(
      `Swift.Canvas colorMode must be one of ${canvasColorModes.join(', ')}`,
    )
  return (
    <NativeCanvas
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      ops={ops}
      opaque={opaque}
      colorMode={colorMode}
      rendersAsynchronously={rendersAsynchronously}
      onNativeCanvasSizeChange={({ nativeEvent }) => {
        const { width, height } = nativeEvent
        if (
          !Number.isFinite(width) ||
          !Number.isFinite(height) ||
          width < 0 ||
          height < 0
        )
          throw new Error('Swift.Canvas emitted an invalid size')
        setSize((current) =>
          current !== null && current.width === width && current.height === height
            ? current
            : { width, height },
        )
      }}
    />
  )
}

// SwiftUI's Table: native owns the headers and sort indicators and draws a cell by looking
// up the content React rendered for its row and column. place it where it can take a
// bounded height, as a List is.
export function Table<Item extends object>({
  data,
  idKey,
  columns,
  sort,
  onSortChange,
  revision = 0,
  children,
  style,
  swiftStyle,
  ...props
}: TableProps<Item>) {
  if (typeof children !== 'function')
    throw new Error(
      'Swift.Table takes a render function of its item and column; pass (item, column) => content',
    )
  if (!Array.isArray(data)) throw new Error('Swift.Table data must be an array of items')
  if (!Array.isArray(columns) || columns.length === 0)
    throw new Error('Swift.Table columns must be a non-empty array of { id, title }')
  const columnIds = new Set<string>()
  for (const column of columns) {
    if (typeof column.id !== 'string' || !column.id)
      throw new Error('Swift.Table column ids must be non-empty strings')
    if (typeof column.title !== 'string' || !column.title)
      throw new Error(`Swift.Table column ${column.id} needs a non-empty title`)
    if (columnIds.has(column.id))
      throw new Error(`Swift.Table column id ${column.id} appears twice`)
    columnIds.add(column.id)
  }
  const sortable = onSortChange !== undefined
  if (sortable && sort === undefined)
    throw new Error(
      'Swift.Table onSortChange needs sort, the sorted column or null for none',
    )
  if (!sortable && sort !== undefined)
    throw new Error('Swift.Table sort needs onSortChange, which makes the headers sort')
  if (sort) {
    if (!columnIds.has(sort.column))
      throw new Error(`Swift.Table sort column ${sort.column} is not one of its columns`)
    if (!tableSortDirections.includes(sort.direction))
      throw new Error(
        `Swift.Table sort direction must be one of ${tableSortDirections.join(', ')}`,
      )
  }
  const controlled = useControlled<{
    sort: string
    eventCount: number
    revision: number
  }>((event) => {
    const next: unknown = JSON.parse(event.sort)
    if (
      next === null ||
      typeof next !== 'object' ||
      !('column' in next) ||
      typeof next.column !== 'string' ||
      !('ascending' in next) ||
      typeof next.ascending !== 'boolean'
    )
      throw new Error('Swift.Table emitted an invalid sort')
    const change: TableSort = {
      column: next.column,
      direction: next.ascending ? 'ascending' : 'descending',
    }
    onSortChange?.(change)
  }, revision)
  const ids = new Set<string>()
  const key = idKey ?? 'id'
  const rows = data.map((item) => {
    const raw: unknown = Reflect.get(item, key)
    if (typeof raw !== 'string' && typeof raw !== 'number')
      throw new Error(
        `Swift.Table item ids must be strings or numbers; ${String(key)} is ${typeof raw}`,
      )
    const id = String(raw)
    if (ids.has(id)) throw new Error(`Swift.Table item id ${id} appears twice`)
    ids.add(id)
    return { id, item }
  })
  return (
    <NativeTable
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      rows={JSON.stringify(rows.map(({ id }) => ({ id })))}
      columns={JSON.stringify(columns.map(({ id, title }) => ({ id, title })))}
      sortable={sortable}
      sort={
        sort
          ? JSON.stringify({
              column: sort.column,
              ascending: sort.direction === 'ascending',
            })
          : ''
      }
      acknowledgedEvent={controlled.acknowledgedEvent}
      revision={revision}
      onNativeTableSortChange={({ nativeEvent }) =>
        controlled.onNativeChange(nativeEvent)
      }
    >
      {rows.flatMap(({ id, item }) =>
        columns.map((column) => {
          const content = children(item, column)
          assertOneNativeChildren(content, 'Swift.Table')
          return (
            <NativeTableCell
              key={`${id}\u0000${column.id}`}
              rowId={id}
              columnId={column.id}
            >
              <InsideContainer value={true}>{content}</InsideContainer>
            </NativeTableCell>
          )
        }),
      )}
    </NativeTable>
  )
}

export function ScrollView({
  axes = 'vertical',
  showsIndicators = true,
  children,
  swiftStyle,
  style,
  ...props
}: ScrollViewProps) {
  if (!scrollViewAxes.includes(axes))
    throw new Error(`Swift.ScrollView axes must be one of ${scrollViewAxes.join(', ')}`)
  assertOneNativeChildren(children, 'Swift.ScrollView')
  return (
    <NativeScrollView
      {...props}
      style={viewportStyle(style)}
      axes={axes}
      showsIndicators={showsIndicators}
      {...swiftStyleProps(swiftStyle)}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeScrollView>
  )
}

function unitPoint(anchor: UnitPoint): { x: number; y: number } {
  if (typeof anchor === 'string') {
    if (!Object.hasOwn(unitPoints, anchor))
      throw new Error(
        `Swift.ScrollViewProxy.scrollTo anchor must be a UnitPoint: one of ${Object.keys(unitPoints).join(', ')}, or { x, y }`,
      )
    return unitPoints[anchor]
  }
  if (
    typeof anchor !== 'object' ||
    !Number.isFinite(anchor.x) ||
    !Number.isFinite(anchor.y)
  )
    throw new Error(
      'Swift.ScrollViewProxy.scrollTo anchor { x, y } must be finite numbers',
    )
  return anchor
}

function scrollViewReader() {
  let host: ElementRef<typeof NativeScrollViewReader> | null = null
  let building = false
  const proxy: ScrollViewProxy = {
    scrollTo(id, anchor) {
      if (building)
        throw new Error(
          'Swift.ScrollViewProxy.scrollTo cannot run while Swift.ScrollViewReader builds its content; call it from an event handler or effect',
        )
      if (typeof id !== 'string')
        throw new Error(
          'Swift.ScrollViewProxy.scrollTo id must be a string matching a swiftStyle.id',
        )
      const point = anchor == null ? null : unitPoint(anchor)
      if (!host)
        throw new Error(
          'Swift.ScrollViewProxy.scrollTo needs its Swift.ScrollViewReader mounted',
        )
      ScrollViewReaderCommands.scrollTo(
        host,
        id,
        point !== null,
        point?.x ?? 0,
        point?.y ?? 0,
      )
    },
  }
  return {
    attach(element: ElementRef<typeof NativeScrollViewReader> | null) {
      host = element
    },
    build(content: (proxy: ScrollViewProxy) => ReactNode) {
      building = true
      try {
        return content(proxy)
      } finally {
        building = false
      }
    },
  }
}

export function ScrollViewReader({
  children,
  style,
  swiftStyle,
  ...props
}: ScrollViewReaderProps) {
  const [reader] = useState(scrollViewReader)
  if (typeof children !== 'function')
    throw new Error(
      'Swift.ScrollViewReader takes a render function of its proxy; pass (proxy) => content',
    )
  const content = reader.build(children)
  assertOneNativeChildren(content, 'Swift.ScrollViewReader')
  return (
    <NativeScrollViewReader
      {...props}
      {...swiftStyleProps(swiftStyle)}
      ref={(element) => reader.attach(element)}
      style={viewportStyle(style)}
    >
      <InsideContainer value={true}>{content}</InsideContainer>
    </NativeScrollViewReader>
  )
}

export function LazyVStack({
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: LazyVStackProps) {
  if (!lazyVStackAlignments.includes(alignment))
    throw new Error(
      `Swift.LazyVStack alignment must be one of ${lazyVStackAlignments.join(', ')}`,
    )
  if (spacing !== undefined && (!Number.isFinite(spacing) || spacing < 0))
    throw new Error('Swift.LazyVStack spacing must be a non-negative number')
  assertOneNativeChildren(children, 'Swift.LazyVStack')
  return (
    <NativeLazyVStack
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment}
      spacing={spacing ?? -1}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLazyVStack>
  )
}

export function LazyHStack({
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: LazyHStackProps) {
  if (!lazyHStackAlignments.includes(alignment))
    throw new Error(
      `Swift.LazyHStack alignment must be one of ${lazyHStackAlignments.join(', ')}`,
    )
  if (spacing !== undefined && (!Number.isFinite(spacing) || spacing < 0))
    throw new Error('Swift.LazyHStack spacing must be a non-negative number')
  assertOneNativeChildren(children, 'Swift.LazyHStack')
  return (
    <NativeLazyHStack
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment}
      spacing={spacing ?? -1}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLazyHStack>
  )
}

export function LazyVGrid({
  columns,
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: LazyVGridProps) {
  if (!gridHorizontalAlignments.includes(alignment))
    throw new Error('Swift.LazyVGrid alignment must be leading, center, or trailing')
  assertOneNativeChildren(children, 'Swift.LazyVGrid')
  return (
    <NativeLazyVGrid
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      columns={gridItems(columns, 'Swift.LazyVGrid')}
      alignment={alignment}
      spacing={gridSpacing(spacing, 'Swift.LazyVGrid')}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLazyVGrid>
  )
}

export function LazyHGrid({
  rows,
  alignment = 'center',
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: LazyHGridProps) {
  if (!gridVerticalAlignments.includes(alignment))
    throw new Error('Swift.LazyHGrid alignment must be a SwiftUI VerticalAlignment')
  assertOneNativeChildren(children, 'Swift.LazyHGrid')
  return (
    <NativeLazyHGrid
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      rows={gridItems(rows, 'Swift.LazyHGrid')}
      alignment={alignment}
      spacing={gridSpacing(spacing, 'Swift.LazyHGrid')}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLazyHGrid>
  )
}

export function Grid({
  alignment = 'center',
  horizontalSpacing,
  verticalSpacing,
  children,
  style,
  swiftStyle,
  ...props
}: GridProps) {
  if (!gridAlignments.includes(alignment))
    throw new Error('Swift.Grid alignment must be a SwiftUI Alignment')
  assertOneNativeChildren(children, 'Swift.Grid')
  return (
    <NativeGrid
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment}
      horizontalSpacing={gridSpacing(horizontalSpacing, 'Swift.Grid horizontal')}
      verticalSpacing={gridSpacing(verticalSpacing, 'Swift.Grid vertical')}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGrid>
  )
}

export function GridRow({
  alignment,
  children,
  style,
  swiftStyle,
  ...props
}: GridRowProps) {
  if (alignment !== undefined && !gridVerticalAlignments.includes(alignment))
    throw new Error('Swift.GridRow alignment must be a SwiftUI VerticalAlignment')
  assertOneNativeChildren(children, 'Swift.GridRow')
  return (
    <NativeGridRow
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment ?? ''}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGridRow>
  )
}

export function LabeledContent({
  label,
  value,
  systemImage,
  children,
  style,
  swiftStyle,
  ...props
}: LabeledContentProps) {
  const content = labeledContentProps({
    label,
    value,
    systemImage,
    hasChildren: Children.toArray(children).length > 0,
  })
  assertOneNativeChildren(children, 'Swift.LabeledContent')
  return (
    <NativeLabeledContent
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      label={content.label}
      value={content.value}
      systemImage={content.systemImage}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLabeledContent>
  )
}

export function GroupBox({
  label,
  children,
  style,
  swiftStyle,
  ...props
}: GroupBoxProps) {
  if (label !== undefined && typeof label !== 'string')
    throw new Error('GroupBox label must be a string when provided')
  assertOneNativeChildren(children, 'Swift.GroupBox')
  return (
    <NativeGroupBox
      {...props}
      {...swiftStyleProps(swiftStyle)}
      label={label ?? ''}
      style={[{ alignSelf: 'stretch' }, style]}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGroupBox>
  )
}

export function ViewThatFits({
  axes = 'both',
  children,
  style,
  swiftStyle,
  ...props
}: ViewThatFitsProps) {
  if (swiftSystemVersion() < 16)
    throw new Error('Swift.ViewThatFits requires iOS 16 or newer')
  if (!viewThatFitsAxes.includes(axes))
    throw new Error(
      `Swift.ViewThatFits axes must be one of ${viewThatFitsAxes.join(', ')}`,
    )
  assertOneNativeChildren(children, 'Swift.ViewThatFits')
  assertNoGreedyContainer(children, 'Swift.ViewThatFits')
  return (
    <NativeViewThatFits
      {...props}
      {...swiftStyleProps(swiftStyle)}
      axes={axes}
      style={[{ alignSelf: 'stretch' }, style]}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeViewThatFits>
  )
}

// a button renders text from its label props or a custom label view from its
// children, never both: children are the whole Button(action:) label, so any text
// label content alongside them is ambiguous and fails here instead of in SwiftUI.
// the label props build the same children, so SwiftUI draws one label either way.
export function Button({
  onPress,
  label = '',
  systemImage = '',
  buttonRole = '',
  children,
  swiftStyle,
  style,
  ...props
}: ButtonProps) {
  if (typeof label !== 'string') throw new Error('Button label must be a string')
  const hasChildren = Children.toArray(children).length > 0
  if (hasChildren && (label !== '' || systemImage !== ''))
    throw new Error('Swift.Button takes either a label or children')
  if (!label && !systemImage && !hasChildren)
    throw new Error('Button needs a label, a systemImage, or both')
  if (buttonRole)
    assertSwiftUIValue(
      'iOS.Button.buttonRole',
      'ButtonRole',
      buttonRole,
      swiftSystemVersion(),
    )
  assertOneNativeChildren(children, 'Swift.Button')
  // an icon-only button shows the image alone, so no title spacing is reserved
  const content = hasChildren ? (
    children
  ) : label && systemImage ? (
    <Label label={label} systemImage={systemImage} />
  ) : systemImage ? (
    <Image systemName={systemImage} />
  ) : (
    <Text text={label} />
  )
  return (
    <NativeButton
      {...props}
      style={style}
      {...swiftStyleProps(swiftStyle)}
      buttonRole={buttonRole}
      onNativeButtonPress={() => onPress?.()}
    >
      <InsideContainer value={true}>{content}</InsideContainer>
    </NativeButton>
  )
}

function flattenGlassStyle(input: StyleProp<ViewStyle>, into: CSSProperties) {
  if (!input || typeof input !== 'object') return
  if (Array.isArray(input)) {
    for (const item of input) flattenGlassStyle(item, into)
    return
  }
  for (const [key, value] of Object.entries(input)) {
    if (value !== undefined) Reflect.set(into, key, value)
  }
}

export function GlassEffect({
  glass = 'regular',
  interactive = false,
  shape,
  cornerRadius,
  tint,
  skin,
  skinState,
  children,
  style,
  swiftStyle,
  ...props
}: GlassEffectProps) {
  const activeSkin = use(SkinContext)
  const skinRole = skin ?? (activeSkin?.roles.has('ios.glass') ? 'ios.glass' : undefined)
  if (skinRole && activeSkin?.roles.has(skinRole)) {
    const merged: CSSProperties = { alignSelf: 'stretch' }
    const roleHasRadius = activeSkin.parts[skinRole]?.style?.borderRadius !== undefined
    if (cornerRadius !== undefined && !roleHasRadius)
      merged.borderRadius = shape === 'rectangle' ? 0 : cornerRadius
    flattenGlassStyle(style, merged)
    if (props.pointerEvents) Reflect.set(merged, 'pointerEvents', props.pointerEvents)
    const state: SkinnedState = {
      ...(interactive ? { interactive: true } : undefined),
      effect: glass,
      ...skinState,
    }
    return (
      <Skinned skin={skinRole} state={state} style={merged}>
        {children}
      </Skinned>
    )
  }
  if (!glassEffects.includes(glass))
    throw new Error(`Swift.GlassEffect glass must be one of ${glassEffects.join(', ')}`)
  if (shape !== undefined && !glassEffectShapes.includes(shape))
    throw new Error(
      `Swift.GlassEffect shape must be one of ${glassEffectShapes.join(', ')}`,
    )
  if (cornerRadius !== undefined && (!Number.isFinite(cornerRadius) || cornerRadius < 0))
    throw new Error('Swift.GlassEffect cornerRadius must be a non-negative number')
  if (shape !== undefined && shape !== 'roundedRectangle' && cornerRadius !== undefined)
    throw new Error('Swift.GlassEffect cornerRadius requires shape="roundedRectangle"')
  assertOneNativeChildren(children, 'Swift.GlassEffect')
  // the SDK's shapes; a radius alone rounds the default rectangle, as it clips the children
  const nativeShape =
    shape === 'rectangle' ||
    shape === 'roundedRectangle' ||
    (shape === undefined && cornerRadius !== undefined)
      ? 'rect'
      : shape === 'containerRelativeShape'
        ? 'containerRelative'
        : (shape ?? '')
  return (
    <NativeGlass
      {...props}
      {...swiftStyleProps({
        ...(cornerRadius !== undefined ? { cornerRadius } : {}),
        ...swiftStyle,
      })}
      style={[{ alignSelf: 'stretch' }, style]}
      glassEffect={glass}
      interactive={interactive}
      shape={nativeShape}
      cornerRadius={shape === 'rectangle' ? 0 : (cornerRadius ?? 0)}
      tint={tint}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGlass>
  )
}

export function GlassEffectContainer({
  spacing,
  children,
  style,
  swiftStyle,
  ...props
}: GlassEffectContainerProps) {
  if (swiftSystemVersion() < 26)
    throw new Error('Swift.GlassEffectContainer requires iOS 26 or newer')
  if (spacing !== undefined && !Number.isFinite(spacing))
    throw new Error('Swift.GlassEffectContainer spacing must be finite')
  assertOneNativeChildren(children, 'Swift.GlassEffectContainer')
  return (
    <NativeGlassEffectContainer
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      spacing={spacing ?? 0}
      hasSpacing={spacing !== undefined}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGlassEffectContainer>
  )
}

// the content builder runs only after SwiftUI supplies real geometry. native
// transport keeps frames as data; the public proxy preserves the SDK method.
type GeometrySnapshot = {
  size: GeometryProxy['size']
  safeAreaInsets: GeometryProxy['safeAreaInsets']
  globalFrame: ReturnType<GeometryProxy['frame']>
  localFrame: ReturnType<GeometryProxy['frame']>
}

function geometryNumber(value: unknown): number | undefined {
  return typeof value === 'number' && Number.isFinite(value) ? value : undefined
}

function sameGeometry(a: GeometrySnapshot | null, b: GeometrySnapshot): boolean {
  if (!a) return false
  return (
    a.size.width === b.size.width &&
    a.size.height === b.size.height &&
    a.globalFrame.x === b.globalFrame.x &&
    a.globalFrame.y === b.globalFrame.y &&
    a.globalFrame.width === b.globalFrame.width &&
    a.globalFrame.height === b.globalFrame.height &&
    a.localFrame.x === b.localFrame.x &&
    a.localFrame.y === b.localFrame.y &&
    a.localFrame.width === b.localFrame.width &&
    a.localFrame.height === b.localFrame.height &&
    a.safeAreaInsets.top === b.safeAreaInsets.top &&
    a.safeAreaInsets.leading === b.safeAreaInsets.leading &&
    a.safeAreaInsets.bottom === b.safeAreaInsets.bottom &&
    a.safeAreaInsets.trailing === b.safeAreaInsets.trailing
  )
}

export function GeometryReader({
  children,
  style,
  swiftStyle,
  ...props
}: GeometryReaderProps) {
  const [geometry, setGeometry] = useState<GeometryProxy | null>(null)
  const latest = useRef<GeometrySnapshot | null>(null)
  if (typeof children !== 'function')
    throw new Error(
      'Swift.GeometryReader takes a render function of its geometry; pass (geometry) => content',
    )
  const content = geometry === null ? null : children(geometry)
  assertOneNativeChildren(content, 'Swift.GeometryReader')
  return (
    <NativeGeometryReader
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      onNativeGeometryReaderChange={({ nativeEvent: values }) => {
        const fields = [
          'x',
          'y',
          'width',
          'height',
          'localX',
          'localY',
          'localWidth',
          'localHeight',
          'sizeWidth',
          'sizeHeight',
          'safeAreaTop',
          'safeAreaLeading',
          'safeAreaBottom',
          'safeAreaTrailing',
        ] as const
        for (const field of fields) {
          if (geometryNumber(values?.[field]) === undefined)
            throw new Error('Swift.GeometryReader emitted an invalid geometry')
        }
        const next: GeometrySnapshot = {
          size: { width: values.sizeWidth, height: values.sizeHeight },
          safeAreaInsets: {
            top: values.safeAreaTop,
            leading: values.safeAreaLeading,
            bottom: values.safeAreaBottom,
            trailing: values.safeAreaTrailing,
          },
          globalFrame: {
            x: values.x,
            y: values.y,
            width: values.width,
            height: values.height,
          },
          localFrame: {
            x: values.localX,
            y: values.localY,
            width: values.localWidth,
            height: values.localHeight,
          },
        }
        if (sameGeometry(latest.current, next)) return
        latest.current = next
        setGeometry({
          size: next.size,
          safeAreaInsets: next.safeAreaInsets,
          frame(coordinateSpace) {
            if (coordinateSpace === 'global') return { ...next.globalFrame }
            if (coordinateSpace === 'local') return { ...next.localFrame }
            throw new Error(
              'Swift.GeometryProxy.frame supports global and local coordinate spaces; named spaces are not yet bound',
            )
          },
        })
      }}
    >
      <InsideContainer value={true}>{content}</InsideContainer>
    </NativeGeometryReader>
  )
}

function validDate(value: unknown): value is Date {
  return value instanceof Date && Number.isFinite(value.getTime())
}

// the schedule as the native view's private props. dates travel as ms since the epoch.
function timelineScheduleProps(schedule: TimelineViewProps['schedule']) {
  if (schedule === 'everyMinute')
    return { schedule: 'everyMinute', startDate: 0, interval: 0, dates: '[]' }
  if (schedule !== null && typeof schedule === 'object') {
    if (schedule.type === 'periodic') {
      if (!validDate(schedule.from))
        throw new Error('Swift.TimelineView periodic schedule from must be a valid Date')
      if (
        typeof schedule.by !== 'number' ||
        !Number.isFinite(schedule.by) ||
        schedule.by <= 0
      )
        throw new Error(
          'Swift.TimelineView periodic schedule by must be a positive number of seconds',
        )
      return {
        schedule: 'periodic',
        startDate: schedule.from.getTime(),
        interval: schedule.by,
        dates: '[]',
      }
    }
    if (schedule.type === 'explicit') {
      if (!Array.isArray(schedule.dates) || !schedule.dates.every(validDate))
        throw new Error(
          'Swift.TimelineView explicit schedule dates must be an array of valid Dates',
        )
      return {
        schedule: 'explicit',
        startDate: 0,
        interval: 0,
        dates: JSON.stringify(schedule.dates.map((date) => date.getTime())),
      }
    }
  }
  throw new Error(
    "Swift.TimelineView schedule must be 'everyMinute', { type: 'periodic', from, by } or { type: 'explicit', dates }",
  )
}

// native runs the schedule and reports each entry's date and cadence; the content
// closure runs in JavaScript with that context. no placeholder context is delivered,
// so nothing renders until the first entry, which SwiftUI reports as the view appears.
export function TimelineView({
  schedule,
  children,
  style,
  swiftStyle,
  ...props
}: TimelineViewProps) {
  const [context, setContext] = useState<TimelineViewContext | null>(null)
  const latest = useRef<TimelineViewContext | null>(null)
  if (typeof children !== 'function')
    throw new Error(
      'Swift.TimelineView takes a render function of its context; pass (context) => content',
    )
  const scheduleProps = timelineScheduleProps(schedule)
  const content = context === null ? null : children(context)
  assertOneNativeChildren(content, 'Swift.TimelineView')
  return (
    <NativeTimelineView
      {...props}
      {...swiftStyleProps(swiftStyle)}
      {...scheduleProps}
      style={[{ alignSelf: 'stretch' }, style]}
      onNativeTimelineViewTick={({ nativeEvent }) => {
        const time = nativeEvent?.time
        const cadence = timelineCadences.find((value) => value === nativeEvent?.cadence)
        if (typeof time !== 'number' || !Number.isFinite(time) || cadence === undefined)
          throw new Error('Swift.TimelineView emitted an invalid context')
        if (latest.current?.date.getTime() === time && latest.current.cadence === cadence)
          return
        latest.current = { date: new Date(time), cadence }
        setContext(latest.current)
      }}
    >
      <InsideContainer value={true}>{content}</InsideContainer>
    </NativeTimelineView>
  )
}

export function ControlGroup({
  label = '',
  systemImage = '',
  controlGroupStyle = 'automatic',
  children,
  style,
  swiftStyle,
  ...props
}: ControlGroupProps) {
  if (typeof label !== 'string' || typeof systemImage !== 'string')
    throw new Error('Swift.ControlGroup label and systemImage must be strings')
  assertSwiftUIValue(
    'iOS.ControlGroup.controlGroupStyle',
    'ControlGroupStyle',
    controlGroupStyle,
    swiftSystemVersion(),
  )
  assertOneNativeChildren(children, 'Swift.ControlGroup')
  return (
    <NativeControlGroup
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      label={label}
      systemImage={systemImage}
      controlGroupStyle={controlGroupStyle}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeControlGroup>
  )
}

export function DisclosureGroup({
  label,
  isExpanded,
  onIsExpandedChange,
  revision = 0,
  children,
  style,
  swiftStyle,
  ...props
}: DisclosureGroupProps) {
  if (typeof label !== 'string' || !label)
    throw new Error('Swift.DisclosureGroup label must be a non-empty string')
  if (typeof isExpanded !== 'boolean')
    throw new Error('Swift.DisclosureGroup isExpanded must be a boolean')
  assertOneNativeChildren(children, 'Swift.DisclosureGroup')
  const controlled = useControlled<{
    value: boolean
    eventCount: number
    revision: number
  }>((event) => onIsExpandedChange(event.value), revision)
  return (
    <NativeDisclosureGroup
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      label={label}
      isExpanded={isExpanded}
      acknowledgedEvent={controlled.acknowledgedEvent}
      revision={revision}
      onNativeDisclosureGroupIsExpandedChange={({ nativeEvent }) =>
        controlled.onNativeChange(nativeEvent)
      }
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeDisclosureGroup>
  )
}

export function Divider({ children, style, swiftStyle, ...props }: DividerProps) {
  const inside = useContext(InsideContainer)
  if (Children.toArray(children).length > 0)
    throw new Error('Swift.Divider holds no content')
  return (
    <NativeDivider
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={
        inside ? style : [{ alignSelf: 'stretch', height: 1 / devicePixelRatio }, style]
      }
    />
  )
}

export function Link({
  destination,
  label = '',
  children,
  style,
  swiftStyle,
  ...props
}: LinkProps) {
  if (typeof destination !== 'string' || !destination)
    throw new Error('Swift.Link destination must be a non-empty string')
  try {
    new URL(destination)
  } catch {
    throw new Error('Swift.Link destination must be a parseable URL')
  }
  // composed children win over the label string, so a conditional label view falls
  // back to the label when it is absent.
  if (Children.toArray(children).length === 0 && !label)
    throw new Error('Swift.Link needs a label or children')
  assertOneNativeChildren(children, 'Swift.Link')
  return (
    <NativeLink
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      destination={destination}
      label={label}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeLink>
  )
}

export function Group({ children, style, swiftStyle, ...props }: GroupProps) {
  assertOneNativeChildren(children, 'Swift.Group')
  return (
    <NativeGroup
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeGroup>
  )
}

export function OverlayContent({ children, style, ...props }: OverlayContentProps) {
  assertOneNativeChildren(children, 'Swift.Overlay.Content')
  return (
    <NativeOverlayContent {...props} style={style}>
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeOverlayContent>
  )
}

function OverlayFn({ alignment = 'center', children, style, ...props }: OverlayProps) {
  if (!zStackAlignments.includes(alignment))
    throw new Error(
      `Swift.Overlay alignment must be one of ${zStackAlignments.join(', ')}`,
    )
  const markers = Children.toArray(children).filter(
    (child) => isValidElement(child) && child.type === OverlayContent,
  )
  if (markers.length > 1)
    throw new Error('Swift.Overlay takes a single Overlay.Content child')
  assertOneNativeChildren(children, 'Swift.Overlay')
  useAssertGreedyContentBounded(children, style, 'Swift.Overlay')
  return (
    <NativeOverlay
      {...props}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment}
      slotName=""
      slotValues="[]"
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeOverlay>
  )
}

export const Overlay = Object.assign(OverlayFn, { Content: OverlayContent })

function slotOption(options: unknown, field: string): unknown {
  return options !== null && typeof options === 'object'
    ? Reflect.get(options, field)
    : undefined
}

function slotBinding(value: unknown) {
  if (
    value !== null &&
    typeof value === 'object' &&
    'value' in value &&
    'onChange' in value &&
    typeof value.onChange === 'function'
  )
    return { value: value.value, onChange: value.onChange.bind(value) }
}

function ViewSlotFn({ name, options, children, style, ...props }: ViewSlotProps) {
  if (!Object.hasOwn(viewSlotAvailability, name))
    throw new Error(`unknown Swift.ViewSlot: ${name}`)
  if (swiftSystemVersion() < viewSlotAvailability[name])
    throw new Error(
      `Swift.ViewSlot ${name} requires iOS ${viewSlotAvailability[name]} or later`,
    )
  const markers = Children.toArray(children).filter(
    (child) => isValidElement(child) && child.type === OverlayContent,
  )
  if (markers.length !== 1)
    throw new Error('Swift.ViewSlot takes one ViewSlot.Content child')
  assertOneNativeChildren(children, 'Swift.ViewSlot')
  useAssertGreedyContentBounded(children, style, 'Swift.ViewSlot')
  const preferenceEvent = Object.hasOwn(viewSlotEvents, name)
    ? viewSlotEvents[name]
    : undefined
  const onValue = slotOption(options, 'onValue')
  if (preferenceEvent && typeof onValue !== 'function')
    throw new Error(`Swift.ViewSlot ${name}.onValue must be a callback`)
  const values = viewSlotArguments[name].map((argument) => {
    const value = slotOption(options, argument.field)
    // absent optionals encode as null so zero and false stay distinct from omission.
    if (value === undefined && 'optional' in argument && argument.optional) return null
    if (argument.kind === 'bindingBoolean' || argument.kind === 'bindingString') {
      const binding = slotBinding(value)
      if (
        !binding ||
        typeof binding.value !==
          (argument.kind === 'bindingBoolean' ? 'boolean' : 'string')
      )
        throw new Error(
          `Swift.ViewSlot ${name}.${argument.field} must be a ${argument.kind === 'bindingBoolean' ? 'boolean' : 'string'} binding`,
        )
      return String(binding.value)
    }
    if (argument.kind === 'boolean') {
      if (typeof value !== 'boolean')
        throw new Error(`Swift.ViewSlot ${name}.${argument.field} must be a boolean`)
      return String(value)
    }
    if (argument.kind === 'number') {
      if (
        typeof value !== 'number' ||
        !Number.isFinite(value) ||
        ('type' in argument &&
          argument.type.replace(/\?$/, '') === 'Swift.Int' &&
          !Number.isSafeInteger(value))
      )
        throw new Error(`Swift.ViewSlot ${name}.${argument.field} must be a number`)
      return String(value)
    }
    if (argument.kind === 'string') {
      if (typeof value !== 'string')
        throw new Error(`Swift.ViewSlot ${name}.${argument.field} must be a string`)
      return value
    }
    if (typeof value !== 'string' || !Object.hasOwn(argument.cases, value))
      throw new Error(
        `Swift.ViewSlot ${name}.${argument.field} must be a declared SDK case`,
      )
    const availability: unknown = Reflect.get(argument.cases, value)
    if (typeof availability === 'number' && swiftSystemVersion() < availability)
      throw new Error(
        `Swift.ViewSlot ${name}.${argument.field}=${value} is unavailable on this iOS version`,
      )
    return value
  })
  return (
    <NativeOverlay
      {...props}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment="center"
      slotName={name}
      slotValues={JSON.stringify(values)}
      onNativeSDKEvent={({ nativeEvent }) => {
        if (nativeEvent.name !== name)
          throw new Error(`Swift.ViewSlot ${name} emitted an invalid binding event`)
        if (preferenceEvent) {
          let value: unknown
          try {
            value = JSON.parse(nativeEvent.value)
          } catch {
            throw new Error(`Swift.ViewSlot ${name} emitted an invalid preference value`)
          }
          if (!validSDKEventValue(value, preferenceEvent))
            throw new Error(`Swift.ViewSlot ${name} emitted an invalid preference value`)
          if (typeof onValue === 'function') Reflect.apply(onValue, options, [value])
          return
        }
        const argument = viewSlotArguments[name].find(
          (item) => item.kind === 'bindingBoolean' || item.kind === 'bindingString',
        )
        if (!argument)
          throw new Error(`Swift.ViewSlot ${name} emitted an unexpected event`)
        const binding = slotBinding(slotOption(options, argument.field))
        if (!binding)
          throw new Error(`Swift.ViewSlot ${name} emitted an invalid binding event`)
        if (argument.kind === 'bindingBoolean') {
          if (nativeEvent.value !== 'true' && nativeEvent.value !== 'false')
            throw new Error(`Swift.ViewSlot ${name} emitted an invalid boolean binding`)
          binding.onChange(nativeEvent.value === 'true')
        } else {
          binding.onChange(nativeEvent.value)
        }
      }}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeOverlay>
  )
}

export const ViewSlot = Object.assign(ViewSlotFn, { Content: OverlayContent })

export function SwipeActionsActions({
  edge = 'trailing',
  allowsFullSwipe = true,
  children,
  style,
  ...props
}: SwipeActionsActionsProps) {
  if (!swipeActionsEdges.includes(edge))
    throw new Error(
      `Swift.SwipeActions edge must be one of ${swipeActionsEdges.join(', ')}`,
    )
  assertOneNativeChildren(children, 'Swift.SwipeActions.Actions')
  return (
    <NativeSwipeActionsActions
      {...props}
      style={style}
      edge={edge}
      allowsFullSwipe={allowsFullSwipe}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeSwipeActionsActions>
  )
}

function SwipeActionsFn({ children, style, ...props }: SwipeActionsProps) {
  const edges = Children.toArray(children).flatMap((child) =>
    isValidElement<SwipeActionsActionsProps>(child) && child.type === SwipeActionsActions
      ? [child.props.edge ?? 'trailing']
      : [],
  )
  if (new Set(edges).size !== edges.length)
    throw new Error('Swift.SwipeActions takes at most one Actions group per edge')
  assertOneNativeChildren(children, 'Swift.SwipeActions')
  return (
    <NativeSwipeActions {...props} style={[{ alignSelf: 'stretch' }, style]}>
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeSwipeActions>
  )
}

export const SwipeActions = Object.assign(SwipeActionsFn, {
  Actions: SwipeActionsActions,
})

export function Slot({
  height,
  width = 0,
  children,
  style,
  swiftStyle,
  ...props
}: SlotProps) {
  const inside = useContext(InsideContainer)
  if (!inside) throw new Error(`Swift.Slot must be a child of ${containers}`)
  if (!Number.isFinite(height) || height <= 0)
    throw new Error('Swift.Slot height must be a positive number')
  if (!Number.isFinite(width) || width < 0)
    throw new Error('Swift.Slot width must be a non-negative number')
  return (
    <NativeContainerSlot
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={style}
      height={height}
      width={width}
    >
      <InsideContainer value={false}>{children}</InsideContainer>
    </NativeContainerSlot>
  )
}
