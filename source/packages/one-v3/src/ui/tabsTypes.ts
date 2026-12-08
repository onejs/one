import type { PartProps } from './parts'
import type { ChangeDetails } from './primitives/changeDetails'
import type { Orientation } from './primitives/roving'

export type TabsOrientation = Orientation
export type TabsValueChangeReason = 'tab-press' | 'keyboard'
export type TabsValueChangeDetails = ChangeDetails<TabsValueChangeReason>

export type TabsState = { orientation: TabsOrientation }
export type TabsTabState = TabsState & { active: boolean; disabled: boolean }
export type TabsPanelState = TabsState & { hidden: boolean }

// the props both halves take. with no value or default, the first enabled tab
// is active, as Base UI starts.
export type TabsRootOwnProps = {
  value?: string
  defaultValue?: string
  onValueChange?: (value: string, details: TabsValueChangeDetails) => void
  orientation?: TabsOrientation
}

// focus props have no iOS counterpart, where the segments take no focus
export type TabsListOwnProps = {
  // arrows select as they move, rather than waiting for Enter or Space
  activateOnFocus?: boolean
  loopFocus?: boolean
}

export type TabsTabOwnProps = {
  value: string
  disabled?: boolean
  // a closable tab: on web and macOS a close button beside the tab, out of the
  // tab order, and Delete or Backspace on the focused tab, which first moves
  // focus to the next tab (else the previous). phone segments have no close
  onClose?: (event: Event) => void
  // the close button's name, by default "Close" and the tab's own name
  closeLabel?: string
}
export type TabsPanelOwnProps = { value: string; keepMounted?: boolean }

export type TabsRootProps = Omit<PartProps<TabsState>, keyof TabsRootOwnProps> &
  TabsRootOwnProps
export type TabsListProps = PartProps<TabsState> & TabsListOwnProps
export type TabsTabProps = Omit<PartProps<TabsTabState>, keyof TabsTabOwnProps> &
  TabsTabOwnProps
export type TabsPanelProps = Omit<PartProps<TabsPanelState>, keyof TabsPanelOwnProps> &
  TabsPanelOwnProps
