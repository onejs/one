import {
  createContext,
  use,
  type PointerEvent,
  type RefObject,
  type SyntheticEvent,
} from 'react'
import { type ChangeDetails } from './primitives/changeDetails'
import type { aimAt } from './primitives/hoverBridge'
import type { PopoverEngine, PopupAlign, PopupSide } from './primitives/popover'
import type { Orientation } from './primitives/roving'
import type { Typeahead } from './primitives/typeahead'

// the web menu's context, shared by Menu and ContextMenu

export type MenuOpenChangeReason =
  | 'trigger-press'
  | 'trigger-hover'
  | 'cancel-open'
  | 'item-press'
  | 'outside-press'
  | 'escape-key'
  | 'focus-out'
  | 'list-navigation'
  | 'imperative-action'
export type MenuOpenChangeDetails = ChangeDetails<MenuOpenChangeReason>
export type MenuValueChangeDetails = ChangeDetails<'item-press'>
export type MenuActions = { close: () => void }
export type MenuSide = PopupSide
export type MenuAlign = PopupAlign

// 'none' leaves focus where it is, as a submenu opened by hover does
export type OpenFocus = 'first' | 'last' | 'popup' | 'none'

// the submenu open under a menu, closed when another of its items takes focus
export type SubmenuSlot = {
  open: (triggerId: string, close: () => void) => () => void
  closeOthers: (triggerId: string | undefined) => void
  // the pointer heading into the open submenu, past items that must not take focus
  aim: (heading: (x: number, y: number, t: number) => boolean) => void
  aiming: (x: number, y: number, t: number, rest: () => void) => boolean
  isAiming: () => boolean
  land: () => void
}

// the popover engine, with where focus lands when the menu opens
export type MenuContextValue = Omit<
  PopoverEngine<MenuOpenChangeReason>,
  'setPending' | 'show'
> & {
  commandTarget: Element | null | undefined
  directionSource: PopoverEngine<MenuOpenChangeReason>['triggerRef']
  setCommandTarget: (target: Element | null) => void
  setPending: (
    reason: MenuOpenChangeReason,
    event: SyntheticEvent | undefined,
    focus?: OpenFocus,
  ) => void
  show: (
    reason: MenuOpenChangeReason,
    event: SyntheticEvent | undefined,
    focus: OpenFocus,
  ) => void
  // closes the whole menu from its root, as choosing an item in a submenu does
  closeAll: (reason: MenuOpenChangeReason, event: SyntheticEvent | undefined) => void
  submenu: SubmenuSlot
  // the popup's search by typed letters, which a Space inside it continues
  typeahead: Typeahead
  nested: boolean
  popupElement: RefObject<HTMLElement | null>
}

export const MenuContext = createContext<MenuContextValue | null>(null)

export function useMenu() {
  const context = use(MenuContext)
  if (!context) throw new Error('Menu parts must be inside Menu.Root')
  return context
}

export type MenubarContextValue = {
  orientation: Orientation
  disabled: boolean
  register: (
    triggerId: string,
    menu: Pick<MenuContextValue, 'show' | 'close'>,
  ) => () => void
  opened: (triggerId: string, open: boolean) => void
  switchTo: (triggerId: string, event: PointerEvent) => void
  // the pointer left a trigger, the open one's leave carrying the aim at its popup
  leave: (aim?: ReturnType<typeof aimAt>) => void
  step: (triggerId: string, by: 1 | -1, event: SyntheticEvent) => void
}

export const MenubarContext = createContext<MenubarContextValue | null>(null)
