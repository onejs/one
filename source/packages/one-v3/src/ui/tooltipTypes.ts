import type { ChangeDetails } from './primitives/changeDetails'
import type { ReactNode, Ref } from 'react'

export type TooltipOpenChangeReason =
  | 'trigger-hover'
  | 'trigger-focus'
  | 'trigger-press'
  | 'escape-key'
  | 'disabled'
  | 'imperative-action'
export type TooltipOpenChangeDetails = ChangeDetails<TooltipOpenChangeReason>
export type TooltipActions = { close: () => void }

// Base UI's defaults: a hover opens after 600ms and a leave closes at once, and
// within 400ms of one tooltip closing the next in its Provider opens at once
export const TOOLTIP_DELAY = 600
export const TOOLTIP_CLOSE_DELAY = 0
export const TOOLTIP_TIMEOUT = 400

export type TooltipDelays = {
  delay?: number
  closeDelay?: number
  // opens once the pointer has rested this long on the trigger, in place of delay
  restDelay?: number
}

export type TooltipProviderProps = TooltipDelays & {
  timeout?: number
  children?: ReactNode
}

export type TooltipRootOwnProps = TooltipDelays & {
  onOpenChange?: (open: boolean, details: TooltipOpenChangeDetails) => void
  onOpenChangeComplete?: (open: boolean) => void
  actionsRef?: Ref<TooltipActions>
  disabled?: boolean
  // the popup closes when the pointer leaves the trigger, even onto the popup
  disableHoverablePopup?: boolean
  children?: ReactNode
}
