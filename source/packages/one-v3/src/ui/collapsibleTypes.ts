import type { ChangeDetails } from './primitives/changeDetails'

export type CollapsibleOpenChangeReason = 'trigger-press'
export type CollapsibleOpenChangeDetails = ChangeDetails<CollapsibleOpenChangeReason>

export type CollapsibleState = { open: boolean; disabled: boolean }
export type CollapsiblePanelState = CollapsibleState

// the props both halves take, as Base UI's Collapsible
export type CollapsibleRootOwnProps = {
  open?: boolean
  defaultOpen?: boolean
  onOpenChange?: (open: boolean, details: CollapsibleOpenChangeDetails) => void
  disabled?: boolean
}

// a closed panel stays in the tree, hidden
export type CollapsiblePanelOwnProps = { keepMounted?: boolean }
