import type * as Family from './composeTypes'
import type {
  ComposeAlertDialogProps,
  ComposeAnimatedVisibilityProps,
  ComposeAssistChipProps,
  ComposeBadgeProps,
  ComposeBadgedBoxProps,
  ComposeListItemProps,
  ComposeMaterialThemeProps,
  ComposeBoxProps,
  ComposeButtonProps,
  ComposeCardProps,
  ComposeCheckboxProps,
  ComposeColumnProps,
  ComposeContainedLoadingIndicatorProps,
  ComposeDatePickerDialogProps,
  ComposeDatePickerProps,
  ComposeDialogProps,
  ComposeDividerProps,
  ComposeDropdownMenuItemProps,
  ComposeDropdownMenuProps,
  ComposeElevatedCardProps,
  ComposeExposedDropdownMenuBoxProps,
  ComposeExtendedFloatingActionButtonProps,
  ComposeFilterChipProps,
  ComposeFlowRowProps,
  ComposeFloatingActionButtonProps,
  ComposeIconProps,
  ComposeIconButtonProps,
  ComposeInputChipProps,
  ComposeImageProps,
  ComposeLazyColumnProps,
  ComposeLazyRowProps,
  ComposeLoadingIndicatorProps,
  ComposeModalBottomSheetProps,
  ComposeNavigationBarItemProps,
  ComposeNavigationBarProps,
  ComposeOutlinedCardProps,
  ComposeProgressIndicatorProps,
  ComposePullToRefreshBoxProps,
  ComposeRadioButtonProps,
  ComposeRowProps,
  ComposeSpacerProps,
  ComposeSearchBarProps,
  ComposeSegmentedButtonProps,
  ComposeSegmentedButtonRowProps,
  ComposeSliderProps,
  ComposeSnackbarHostProps,
  ComposeSnackbarProps,
  ComposeSuggestionChipProps,
  ComposeSurfaceProps,
  ComposeSwitchProps,
  ComposeTextFieldProps,
  ComposeTextProps,
  ComposeTimePickerDialogProps,
  ComposeTimePickerProps,
  ComposeToggleButtonProps,
  ComposeTooltipBoxProps,
} from './composeTypes'
import type { ReactNode } from 'react'

export { androidColor as Color } from './color/unavailableColors'

// a theme draws nothing, so an app can hold its scheme at a root shared with
// other platforms
export function MaterialTheme({ children }: ComposeMaterialThemeProps): ReactNode {
  return children
}

function unsupported(name: string): never {
  throw new Error(`Compose.${name} requires an Android native build`)
}

export function Column(_props: ComposeColumnProps): never {
  return unsupported('Column')
}

export function Row(_props: ComposeRowProps): never {
  return unsupported('Row')
}

export function Spacer(_props: ComposeSpacerProps): never {
  return unsupported('Spacer')
}

export function FlowRow(_props: ComposeFlowRowProps): never {
  return unsupported('FlowRow')
}

export function Box(_props: ComposeBoxProps): never {
  return unsupported('Box')
}

export function Badge(_props: ComposeBadgeProps): never {
  return unsupported('Badge')
}

function BadgedBoxRoot(_props: ComposeBadgedBoxProps): never {
  return unsupported('BadgedBox')
}

export const BadgedBox = /* @__PURE__ */ Object.assign(BadgedBoxRoot, {
  Badge: (_props: { children: ReactNode }): never => unsupported('BadgedBox.Badge'),
})

function ListItemRoot(_props: ComposeListItemProps): never {
  return unsupported('ListItem')
}

export const ListItem = /* @__PURE__ */ Object.assign(ListItemRoot, {
  HeadlineContent: (_props: { children: ReactNode }): never =>
    unsupported('ListItem.HeadlineContent'),
  OverlineContent: (_props: { children: ReactNode }): never =>
    unsupported('ListItem.OverlineContent'),
  SupportingContent: (_props: { children: ReactNode }): never =>
    unsupported('ListItem.SupportingContent'),
  LeadingContent: (_props: { children: ReactNode }): never =>
    unsupported('ListItem.LeadingContent'),
  TrailingContent: (_props: { children: ReactNode }): never =>
    unsupported('ListItem.TrailingContent'),
})

export function Card(_props: ComposeCardProps): never {
  return unsupported('Card')
}

export function ElevatedCard(_props: ComposeElevatedCardProps): never {
  return unsupported('ElevatedCard')
}

export function OutlinedCard(_props: ComposeOutlinedCardProps): never {
  return unsupported('OutlinedCard')
}

export function Surface(_props: ComposeSurfaceProps): never {
  return unsupported('Surface')
}

export function HorizontalDivider(_props: ComposeDividerProps): never {
  return unsupported('HorizontalDivider')
}

export function VerticalDivider(_props: ComposeDividerProps): never {
  return unsupported('VerticalDivider')
}

function FilterChipRoot(_props: ComposeFilterChipProps): never {
  return unsupported('FilterChip')
}

function AssistChipRoot(_props: ComposeAssistChipProps): never {
  return unsupported('AssistChip')
}

function InputChipRoot(_props: ComposeInputChipProps): never {
  return unsupported('InputChip')
}

function SuggestionChipRoot(_props: ComposeSuggestionChipProps): never {
  return unsupported('SuggestionChip')
}

const ChipLabel = (_props: { children: ReactNode }): never => unsupported('Chip.Label')
const ChipLeadingIcon = (_props: { children: ReactNode }): never =>
  unsupported('Chip.LeadingIcon')
const ChipTrailingIcon = (_props: { children: ReactNode }): never =>
  unsupported('Chip.TrailingIcon')
const ChipAvatar = (_props: { children: ReactNode }): never => unsupported('Chip.Avatar')
const ChipIcon = (_props: { children: ReactNode }): never => unsupported('Chip.Icon')

export const AssistChip = /* @__PURE__ */ Object.assign(AssistChipRoot, {
  Label: ChipLabel,
  LeadingIcon: ChipLeadingIcon,
  TrailingIcon: ChipTrailingIcon,
})
export const FilterChip = /* @__PURE__ */ Object.assign(FilterChipRoot, {
  Label: ChipLabel,
  LeadingIcon: ChipLeadingIcon,
  TrailingIcon: ChipTrailingIcon,
})
export const InputChip = /* @__PURE__ */ Object.assign(InputChipRoot, {
  Label: ChipLabel,
  Avatar: ChipAvatar,
  TrailingIcon: ChipTrailingIcon,
})
export const SuggestionChip = /* @__PURE__ */ Object.assign(SuggestionChipRoot, {
  Label: ChipLabel,
  Icon: ChipIcon,
})

export function Text(_props: ComposeTextProps): never {
  return unsupported('Text')
}

export function Icon(_props: ComposeIconProps): never {
  return unsupported('Icon')
}

export function Button(_props: ComposeButtonProps): never {
  return unsupported('Button')
}

export function IconButton(_props: ComposeIconButtonProps): never {
  return unsupported('IconButton')
}

export function FilledIconButton(_props: ComposeIconButtonProps): never {
  return unsupported('FilledIconButton')
}

export function FilledTonalIconButton(_props: ComposeIconButtonProps): never {
  return unsupported('FilledTonalIconButton')
}

export function OutlinedIconButton(_props: ComposeIconButtonProps): never {
  return unsupported('OutlinedIconButton')
}

export const FloatingActionButton = /* @__PURE__ */ Object.assign(
  (_props: ComposeFloatingActionButtonProps): never =>
    unsupported('FloatingActionButton'),
  {
    Icon: (_props: { children: ReactNode }): never =>
      unsupported('FloatingActionButton.Icon'),
  },
)
export const SmallFloatingActionButton = /* @__PURE__ */ Object.assign(
  (_props: ComposeFloatingActionButtonProps): never =>
    unsupported('SmallFloatingActionButton'),
  {
    Icon: (_props: { children: ReactNode }): never =>
      unsupported('SmallFloatingActionButton.Icon'),
  },
)
export const LargeFloatingActionButton = /* @__PURE__ */ Object.assign(
  (_props: ComposeFloatingActionButtonProps): never =>
    unsupported('LargeFloatingActionButton'),
  {
    Icon: (_props: { children: ReactNode }): never =>
      unsupported('LargeFloatingActionButton.Icon'),
  },
)
export const ExtendedFloatingActionButton = /* @__PURE__ */ Object.assign(
  (_props: ComposeExtendedFloatingActionButtonProps): never =>
    unsupported('ExtendedFloatingActionButton'),
  {
    Icon: (_props: { children: ReactNode }): never =>
      unsupported('ExtendedFloatingActionButton.Icon'),
    Text: (_props: { children: ReactNode }): never =>
      unsupported('ExtendedFloatingActionButton.Text'),
  },
)

export function ToggleButton(_props: ComposeToggleButtonProps): never {
  return unsupported('ToggleButton')
}

export function IconToggleButton(_props: ComposeToggleButtonProps): never {
  return unsupported('IconToggleButton')
}

export function FilledIconToggleButton(_props: ComposeToggleButtonProps): never {
  return unsupported('FilledIconToggleButton')
}

export function OutlinedIconToggleButton(_props: ComposeToggleButtonProps): never {
  return unsupported('OutlinedIconToggleButton')
}

export function SingleChoiceSegmentedButtonRow(
  _props: ComposeSegmentedButtonRowProps,
): never {
  return unsupported('SingleChoiceSegmentedButtonRow')
}

export function MultiChoiceSegmentedButtonRow(
  _props: ComposeSegmentedButtonRowProps,
): never {
  return unsupported('MultiChoiceSegmentedButtonRow')
}

export function SegmentedButton(_props: ComposeSegmentedButtonProps): never {
  return unsupported('SegmentedButton')
}

export function Switch(_props: ComposeSwitchProps): never {
  return unsupported('Switch')
}

export function Checkbox(_props: ComposeCheckboxProps): never {
  return unsupported('Checkbox')
}

export function RadioButton(_props: ComposeRadioButtonProps): never {
  return unsupported('RadioButton')
}

export function TextField(_props: ComposeTextFieldProps): never {
  return unsupported('TextField')
}

export function Slider(_props: ComposeSliderProps): never {
  return unsupported('Slider')
}

export function AlertDialog(_props: ComposeAlertDialogProps): never {
  return unsupported('AlertDialog')
}

export function Dialog(_props: ComposeDialogProps): never {
  return unsupported('Dialog')
}

export function LazyColumn(_props: ComposeLazyColumnProps): never {
  return unsupported('LazyColumn')
}

export function LazyRow(_props: ComposeLazyRowProps): never {
  return unsupported('LazyRow')
}

export function Image(_props: ComposeImageProps): never {
  return unsupported('Image')
}

export function Snackbar(_props: ComposeSnackbarProps): never {
  return unsupported('Snackbar')
}

export function SnackbarHost(_props: ComposeSnackbarHostProps): never {
  return unsupported('SnackbarHost')
}

const ModalBottomSheetRoot = (_props: ComposeModalBottomSheetProps): never =>
  unsupported('ModalBottomSheet')

export const ModalBottomSheet = /* @__PURE__ */ Object.assign(ModalBottomSheetRoot, {
  DragHandle: (_props: { children: ReactNode }): never =>
    unsupported('ModalBottomSheet.DragHandle'),
})

export function NavigationBar(_props: ComposeNavigationBarProps): never {
  return unsupported('NavigationBar')
}

export function NavigationBarItem(_props: ComposeNavigationBarItemProps): never {
  return unsupported('NavigationBarItem')
}

const SearchBarRoot = (_props: ComposeSearchBarProps): never => unsupported('SearchBar')

export const SearchBar = /* @__PURE__ */ Object.assign(SearchBarRoot, {
  LeadingIcon: (_props: { children: ReactNode }): never =>
    unsupported('SearchBar.LeadingIcon'),
  TrailingIcon: (_props: { children: ReactNode }): never =>
    unsupported('SearchBar.TrailingIcon'),
})

const DockedSearchBarRoot = (_props: ComposeSearchBarProps): never =>
  unsupported('DockedSearchBar')

export const DockedSearchBar = /* @__PURE__ */ Object.assign(DockedSearchBarRoot, {
  LeadingIcon: (_props: { children: ReactNode }): never =>
    unsupported('DockedSearchBar.LeadingIcon'),
  TrailingIcon: (_props: { children: ReactNode }): never =>
    unsupported('DockedSearchBar.TrailingIcon'),
})

export function DropdownMenu(_props: ComposeDropdownMenuProps): never {
  return unsupported('DropdownMenu')
}

export function DropdownMenuItem(_props: ComposeDropdownMenuItemProps): never {
  return unsupported('DropdownMenuItem')
}

export function ExposedDropdownMenuBox(
  _props: ComposeExposedDropdownMenuBoxProps,
): never {
  return unsupported('ExposedDropdownMenuBox')
}

export function PullToRefreshBox(_props: ComposePullToRefreshBoxProps): never {
  return unsupported('PullToRefreshBox')
}

export function TooltipBox(_props: ComposeTooltipBoxProps): never {
  return unsupported('TooltipBox')
}

export function AnimatedVisibility(_props: ComposeAnimatedVisibilityProps): never {
  return unsupported('AnimatedVisibility')
}

export function ProgressIndicator(_props: ComposeProgressIndicatorProps): never {
  return unsupported('ProgressIndicator')
}

type ProgressVariantProps = Omit<ComposeProgressIndicatorProps, 'variant'>

export function LinearProgressIndicator(_props: ProgressVariantProps): never {
  return unsupported('LinearProgressIndicator')
}

export function CircularProgressIndicator(_props: ProgressVariantProps): never {
  return unsupported('CircularProgressIndicator')
}

export function LinearWavyProgressIndicator(_props: ProgressVariantProps): never {
  return unsupported('LinearWavyProgressIndicator')
}

export function CircularWavyProgressIndicator(_props: ProgressVariantProps): never {
  return unsupported('CircularWavyProgressIndicator')
}

export function LoadingIndicator(_props: ComposeLoadingIndicatorProps): never {
  return unsupported('LoadingIndicator')
}

export function ContainedLoadingIndicator(
  _props: ComposeContainedLoadingIndicatorProps,
): never {
  return unsupported('ContainedLoadingIndicator')
}

export function DatePicker(_props: ComposeDatePickerProps): never {
  return unsupported('DatePicker')
}

export function TimePicker(_props: ComposeTimePickerProps): never {
  return unsupported('TimePicker')
}

export function DatePickerDialog(_props: ComposeDatePickerDialogProps): never {
  return unsupported('DatePickerDialog')
}

export function TimePickerDialog(_props: ComposeTimePickerDialogProps): never {
  return unsupported('TimePickerDialog')
}

export function BasicAlertDialog(_props: Family.ComposeBasicAlertDialogProps): never {
  return unsupported('BasicAlertDialog')
}
export function HorizontalCenteredHeroCarousel(
  _props: Family.ComposeHorizontalCenteredHeroCarouselProps,
): never {
  return unsupported('HorizontalCenteredHeroCarousel')
}
export function HorizontalMultiBrowseCarousel(
  _props: Family.ComposeHorizontalMultiBrowseCarouselProps,
): never {
  return unsupported('HorizontalMultiBrowseCarousel')
}
export function HorizontalUncontainedCarousel(
  _props: Family.ComposeHorizontalUncontainedCarouselProps,
): never {
  return unsupported('HorizontalUncontainedCarousel')
}
export function DateRangePicker(_props: Family.ComposeDateRangePickerProps): never {
  return unsupported('DateRangePicker')
}
export function DateRangePickerDialog(
  _props: Family.ComposeDateRangePickerDialogProps,
): never {
  return unsupported('DateRangePickerDialog')
}
export function SyncSwitch(_props: Family.ComposeSyncSwitchProps): never {
  return unsupported('SyncSwitch')
}
export const HorizontalFloatingToolbar = /* @__PURE__ */ Object.assign(
  (_props: Family.ComposeHorizontalFloatingToolbarProps): never =>
    unsupported('HorizontalFloatingToolbar'),
  {
    FloatingActionButton: (_props: Family.ComposeToolbarFabProps): never =>
      unsupported('HorizontalFloatingToolbar.FloatingActionButton'),
  },
)
export const Shape = {
  Star: (_props: Family.ComposeShapeProps): never => unsupported('Shape.Star'),
  PillStar: (_props: Family.ComposeShapeProps): never => unsupported('Shape.PillStar'),
  Pill: (_props: Family.ComposeShapeProps): never => unsupported('Shape.Pill'),
  Circle: (_props: Family.ComposeShapeProps): never => unsupported('Shape.Circle'),
  Rectangle: (_props: Family.ComposeShapeProps): never => unsupported('Shape.Rectangle'),
  Polygon: (_props: Family.ComposeShapeProps): never => unsupported('Shape.Polygon'),
  RoundedCorner: (_props: Family.ComposeShapeProps): never =>
    unsupported('Shape.RoundedCorner'),
}
