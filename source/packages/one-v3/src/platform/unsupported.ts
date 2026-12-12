import { Angle, Gradient, Path, Shading, type CanvasProps } from './canvas'
import { unsupportedControls } from './generated/unsupportedControls'
import type {
  ButtonProps,
  ContextMenuProps,
  ControlGroupProps,
  DisclosureGroupProps,
  DividerProps,
  UIKitViewProps,
  UIKitContentProps,
  FormProps,
  FullScreenCoverProps,
  GlassEffectProps,
  GlassEffectContainerProps,
  GeometryReaderProps,
  TimelineViewProps,
  OutlineGroupProps,
  TableProps,
  GroupProps,
  GroupBoxProps,
  ViewThatFitsProps,
  LabeledContentProps,
  LazyHStackProps,
  LazyVStackProps,
  LazyVGridProps,
  LazyHGridProps,
  GridProps,
  GridRowProps,
  LinkProps,
  ListProps,
  MenuProps,
  NavigationSplitViewColumnProps,
  NavigationSplitViewProps,
  NavigationStackProps,
  OverlayContentProps,
  OverlayProps,
  ViewSlotProps,
  PageProps,
  PagerProps,
  PopoverProps,
  ScrollViewProps,
  ScrollViewReaderProps,
  SectionProps,
  SheetProps,
  SlotProps,
  SpacerProps,
  HStackProps,
  VStackProps,
  SwipeActionsActionsProps,
  SwipeActionsProps,
  TabProps,
  TabSectionProps,
  TabViewProps,
  TabViewBottomAccessoryProps,
  TabViewSlotProps,
  ToolbarItemGroupProps,
  ToolbarItemProps,
  ToolbarProps,
  ToolbarContentProps,
  ToolbarSpacerProps,
  DefaultToolbarItemProps,
  ZStackProps,
  SDKAnimationValue,
  WithAnimationCompletionCriteria,
} from './types'
import type {
  UICollectionView,
  UICollectionViewDiffableDataSource,
  UITableView,
  UITableViewDiffableDataSource,
} from 'one/ios/UIKit'

function TabView(_props: TabViewProps): never {
  throw new Error('iOS.TabView requires an iOS native build')
}
function Tab(_props: TabProps): never {
  throw new Error('iOS.Tab requires an iOS native build')
}
function TabSection(_props: TabSectionProps): never {
  throw new Error('iOS.TabSection requires an iOS native build')
}
function TabViewBottomAccessory(_props: TabViewBottomAccessoryProps): never {
  throw new Error('iOS.TabViewBottomAccessory requires an iOS native build')
}
function TabViewSlot(_props: TabViewSlotProps): never {
  throw new Error('iOS.TabViewSlot requires an iOS native build')
}
function Menu(_props: MenuProps): never {
  throw new Error('iOS.Menu requires an iOS native build')
}
function ContextMenu(_props: ContextMenuProps): never {
  throw new Error('iOS.ContextMenu requires an iOS native build')
}
function Sheet(_props: SheetProps): never {
  throw new Error('iOS.Sheet requires an iOS native build')
}
function FullScreenCover(_props: FullScreenCoverProps): never {
  throw new Error('iOS.FullScreenCover requires an iOS native build')
}
function Popover(_props: PopoverProps): never {
  throw new Error('iOS.Popover requires an iOS native build')
}
function HStack(_props: HStackProps): never {
  throw new Error('iOS.HStack requires an iOS native build')
}
function VStack(_props: VStackProps): never {
  throw new Error('iOS.VStack requires an iOS native build')
}
function ZStack(_props: ZStackProps): never {
  throw new Error('iOS.ZStack requires an iOS native build')
}
function Spacer(_props: SpacerProps): never {
  throw new Error('iOS.Spacer requires an iOS native build')
}
function Form(_props: FormProps): never {
  throw new Error('iOS.Form requires an iOS native build')
}
function Section(_props: SectionProps): never {
  throw new Error('iOS.Section requires an iOS native build')
}
function LabeledContent(_props: LabeledContentProps): never {
  throw new Error('iOS.LabeledContent requires an iOS native build')
}
function GroupBox(_props: GroupBoxProps): never {
  throw new Error('iOS.GroupBox requires an iOS native build')
}
function ViewThatFits(_props: ViewThatFitsProps): never {
  throw new Error('iOS.ViewThatFits requires an iOS native build')
}
function Button(_props: ButtonProps): never {
  throw new Error('iOS.Button requires an iOS native build')
}
function GlassEffect(_props: GlassEffectProps): never {
  throw new Error('iOS.GlassEffect requires an iOS native build')
}
function GlassEffectContainer(_props: GlassEffectContainerProps): never {
  throw new Error('iOS.GlassEffectContainer requires an iOS native build')
}
function GeometryReader(_props: GeometryReaderProps): never {
  throw new Error('iOS.GeometryReader requires an iOS native build')
}
function TimelineView(_props: TimelineViewProps): never {
  throw new Error('iOS.TimelineView requires an iOS native build')
}
function OutlineGroup<Item extends object>(_props: OutlineGroupProps<Item>): never {
  throw new Error('iOS.OutlineGroup requires an iOS native build')
}
function Table<Item extends object>(_props: TableProps<Item>): never {
  throw new Error('iOS.Table requires an iOS native build')
}
function Canvas(_props: CanvasProps): never {
  throw new Error('iOS.Canvas requires an iOS native build')
}
function Slot(_props: SlotProps): never {
  throw new Error('iOS.Slot requires an iOS native build')
}
function List(_props: ListProps): never {
  throw new Error('iOS.List requires an iOS native build')
}
function ScrollViewReader(_props: ScrollViewReaderProps): never {
  throw new Error('iOS.ScrollViewReader requires an iOS native build')
}
function ScrollView(_props: ScrollViewProps): never {
  throw new Error('iOS.ScrollView requires an iOS native build')
}
function LazyVStack(_props: LazyVStackProps): never {
  throw new Error('iOS.LazyVStack requires an iOS native build')
}
function LazyHStack(_props: LazyHStackProps): never {
  throw new Error('iOS.LazyHStack requires an iOS native build')
}
function LazyVGrid(_props: LazyVGridProps): never {
  throw new Error('iOS.LazyVGrid requires an iOS native build')
}
function LazyHGrid(_props: LazyHGridProps): never {
  throw new Error('iOS.LazyHGrid requires an iOS native build')
}
function Grid(_props: GridProps): never {
  throw new Error('iOS.Grid requires an iOS native build')
}
function GridRow(_props: GridRowProps): never {
  throw new Error('iOS.GridRow requires an iOS native build')
}
function ControlGroup(_props: ControlGroupProps): never {
  throw new Error('iOS.ControlGroup requires an iOS native build')
}
function DisclosureGroup(_props: DisclosureGroupProps): never {
  throw new Error('iOS.DisclosureGroup requires an iOS native build')
}
function Divider(_props: DividerProps): never {
  throw new Error('iOS.Divider requires an iOS native build')
}
function UIKitView(_props: UIKitViewProps): never {
  throw new Error('iOS.UIKitView requires an iOS native build')
}
function UIKitContent(_props: UIKitContentProps): never {
  throw new Error('iOS.UIKitContent requires an iOS native build')
}
function collectionCellSource(
  _view: UICollectionView,
): Promise<UICollectionViewDiffableDataSource<number, number>> {
  return Promise.reject(
    new Error('iOS.collectionCellSource requires an iOS native build'),
  )
}
function tableCellSource(
  _view: UITableView,
): Promise<UITableViewDiffableDataSource<number, number>> {
  return Promise.reject(new Error('iOS.tableCellSource requires an iOS native build'))
}
function Link(_props: LinkProps): never {
  throw new Error('iOS.Link requires an iOS native build')
}
function Group(_props: GroupProps): never {
  throw new Error('iOS.Group requires an iOS native build')
}
function OverlayContent(_props: OverlayContentProps): never {
  throw new Error('iOS.Overlay.Content requires an iOS native build')
}
function OverlayFn(_props: OverlayProps): never {
  throw new Error('iOS.Overlay requires an iOS native build')
}
const Overlay = Object.assign(OverlayFn, { Content: OverlayContent })
function ViewSlotFn(_props: ViewSlotProps): never {
  throw new Error('iOS.ViewSlot requires an iOS native build')
}
const ViewSlot = Object.assign(ViewSlotFn, { Content: OverlayContent })
function SwipeActionsActions(_props: SwipeActionsActionsProps): never {
  throw new Error('iOS.SwipeActions.Actions requires an iOS native build')
}
function SwipeActionsFn(_props: SwipeActionsProps): never {
  throw new Error('iOS.SwipeActions requires an iOS native build')
}
const SwipeActions = Object.assign(SwipeActionsFn, { Actions: SwipeActionsActions })
function Page(_props: PageProps): never {
  throw new Error('iOS.Page requires an iOS native build')
}
function Pager(_props: PagerProps): never {
  throw new Error('iOS.Pager requires an iOS native build')
}
function NavigationStack(_props: NavigationStackProps): never {
  throw new Error('iOS.NavigationStack requires an iOS native build')
}
function NavigationSplitViewFn(_props: NavigationSplitViewProps): never {
  throw new Error('iOS.NavigationSplitView requires an iOS native build')
}
function NavigationSplitViewSidebar(_props: NavigationSplitViewColumnProps): never {
  throw new Error('iOS.NavigationSplitView.Sidebar requires an iOS native build')
}
function NavigationSplitViewContent(_props: NavigationSplitViewColumnProps): never {
  throw new Error('iOS.NavigationSplitView.Content requires an iOS native build')
}
function NavigationSplitViewDetail(_props: NavigationSplitViewColumnProps): never {
  throw new Error('iOS.NavigationSplitView.Detail requires an iOS native build')
}
const NavigationSplitView = Object.assign(NavigationSplitViewFn, {
  Sidebar: NavigationSplitViewSidebar,
  Content: NavigationSplitViewContent,
  Detail: NavigationSplitViewDetail,
})
function ToolbarMarker(_props: ToolbarProps): never {
  throw new Error('iOS.Toolbar requires an iOS native build')
}
function ToolbarContent(_props: ToolbarContentProps): never {
  throw new Error('iOS.Toolbar.Content requires an iOS native build')
}
const Toolbar = Object.assign(ToolbarMarker, { Content: ToolbarContent })
function ToolbarItem(_props: ToolbarItemProps): never {
  throw new Error('iOS.ToolbarItem requires an iOS native build')
}
function ToolbarItemGroup(_props: ToolbarItemGroupProps): never {
  throw new Error('iOS.ToolbarItemGroup requires an iOS native build')
}
function ToolbarSpacer(_props: ToolbarSpacerProps): never {
  throw new Error('iOS.ToolbarSpacer requires an iOS native build')
}
function DefaultToolbarItem(_props: DefaultToolbarItemProps): never {
  throw new Error('iOS.DefaultToolbarItem requires an iOS native build')
}
import { ArrangementView } from './ArrangementView.tsx'
import {
  CubicKeyframe,
  KeyframeTrack,
  LinearKeyframe,
  MoveKeyframe,
  SpringKeyframe,
} from './keyframes'
import type {
  KeyframeAnimatorProps,
  KeyframeValue,
  PhaseAnimatorProps,
} from './animatorTypes'
import type { MapWithControlsProps } from './mapControls'
import type { PickerWithChildrenProps } from './pickerChildren'
// the map's controls slot is part of its props on every platform; off ios the
// map itself throws, so children never mount there either.
function MapWithControlsStub(_props: MapWithControlsProps): never {
  throw new Error('iOS.Map requires an iOS native build')
}
// the picker's options slot is part of its props on every platform; off ios
// the picker itself throws, so children never mount there either.
function PickerWithChildrenStub(_props: PickerWithChildrenProps): never {
  throw new Error('iOS.Picker requires an iOS native build')
}
function PhaseAnimator<Phase>(_props: PhaseAnimatorProps<Phase>): never {
  throw new Error('iOS.PhaseAnimator requires an iOS native build')
}
function KeyframeAnimator<Value extends KeyframeValue>(
  _props: KeyframeAnimatorProps<Value>,
): never {
  throw new Error('iOS.KeyframeAnimator requires an iOS native build')
}
export const Swift = {
  ArrangementView,
  TabView,
  Tab,
  TabSection,
  TabViewBottomAccessory,
  TabViewSlot,
  Menu,
  ContextMenu,
  Sheet,
  FullScreenCover,
  Popover,
  HStack,
  VStack,
  ZStack,
  Form,
  Section,
  GlassEffect,
  GlassEffectContainer,
  GeometryReader,
  TimelineView,
  OutlineGroup,
  Table,
  Canvas,
  Angle,
  Path,
  Shading,
  Gradient,
  LabeledContent,
  Button,
  Spacer,
  Slot,
  List,
  ScrollView,
  ScrollViewReader,
  LazyVStack,
  LazyHStack,
  LazyVGrid,
  LazyHGrid,
  Grid,
  GridRow,
  ControlGroup,
  DisclosureGroup,
  Divider,
  UIKitView,
  UIKitContent,
  collectionCellSource,
  tableCellSource,
  Link,
  Group,
  GroupBox,
  ViewThatFits,
  Overlay,
  ViewSlot,
  SwipeActions,
  Pager,
  Page,
  NavigationStack,
  NavigationSplitView,
  Toolbar,
  ToolbarItem,
  ToolbarItemGroup,
  ToolbarSpacer,
  DefaultToolbarItem,
  PhaseAnimator,
  KeyframeAnimator,
  KeyframeTrack,
  LinearKeyframe,
  SpringKeyframe,
  CubicKeyframe,
  MoveKeyframe,
  withAnimation(
    _animation: SDKAnimationValue | null,
    _body: () => void,
    _completion?: () => void,
    _completionCriteria?: WithAnimationCompletionCriteria,
  ): never {
    throw new Error('iOS.withAnimation requires an iOS native build')
  },
  ...unsupportedControls,
  Map: MapWithControlsStub,
  Picker: PickerWithChildrenStub,
}
export type * from './types'
