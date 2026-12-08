import type { ChangeDetails } from './primitives/changeDetails'
import type { Orientation } from './primitives/roving'

export type AccordionOrientation = Orientation
export type AccordionValueChangeReason = 'trigger-press'
export type AccordionValueChangeDetails = ChangeDetails<AccordionValueChangeReason>

export type AccordionState = {
  value: string[]
  disabled: boolean
  orientation: AccordionOrientation
}
export type AccordionItemState = AccordionState & { open: boolean }
export type AccordionPanelState = AccordionItemState

// the props both halves take: the open items' values, one at a time unless
// `multiple`, as Base UI's Accordion
export type AccordionRootOwnProps = {
  value?: string[]
  defaultValue?: string[]
  onValueChange?: (value: string[], details: AccordionValueChangeDetails) => void
  multiple?: boolean
  disabled?: boolean
  orientation?: AccordionOrientation
  // the arrows wrap from the last trigger to the first
  loopFocus?: boolean
  // closed panels stay in the tree, hidden
  keepMounted?: boolean
}

export type AccordionItemOwnProps = {
  // a generated one when omitted
  value?: string
  disabled?: boolean
  onOpenChange?: (open: boolean, details: AccordionValueChangeDetails) => void
}

export type AccordionPanelOwnProps = { keepMounted?: boolean }
