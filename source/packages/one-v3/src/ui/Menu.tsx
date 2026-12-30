import {
  createContext,
  use,
  useId,
  useImperativeHandle,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type KeyboardEvent,
  type PointerEvent,
  type Ref,
  type SyntheticEvent,
} from 'react'
import { createPortal } from 'react-dom'
import { shortcutLabel } from '../commands/definitions'
import { useCommandAction, useCommandState } from '../commands/react'
import { readShortcutText } from '../commands/runtime'
import {
  MenubarContext,
  MenuContext,
  useMenu,
  type MenuContextValue,
  type MenuOpenChangeReason,
  type MenuValueChangeDetails,
  type OpenFocus,
  type SubmenuSlot,
} from './menuContext'
import { controlAttributes, renderPart, stateAttributes, useMergedRefs } from './parts'
import { PopupSheet } from './popupSheet'
import { changeDetails } from './primitives/changeDetails'
import { useFlag } from './primitives/flag'
import { tabbableBeside } from './primitives/focus'
import { AIM_REST_MS, aimAt, createTimer } from './primitives/hoverBridge'
import { listIndex, pageSize } from './primitives/listNavigation'
import {
  placementStyle,
  popupStateAttributes,
  usePopoverEngine,
  useSheetPresentation,
} from './primitives/popover'
import { followPress } from './primitives/pressRelease'
import { RovingContext, useRovingItem } from './primitives/roving'
import { usePopupArrow } from './primitives/sharedPopup'
import { createTypeahead, isTypeaheadKey } from './primitives/typeahead'
import type {
  CheckableItemState,
  MenuArrowProps,
  MenuCheckboxItemProps,
  MenuGroupProps,
  MenuItemIconProps,
  MenuItemSubtitleProps,
  MenuItemIndicatorProps,
  MenuItemProps,
  MenuPopupProps,
  MenuRadioGroupProps,
  MenuRadioItemProps,
  MenuRootProps,
  MenuSubmenuRootProps,
  MenuSubmenuTriggerProps,
  MenuTriggerProps,
  PopupState,
  SubmenuTriggerState,
} from './menuTypes'

export type {
  MenuActions,
  MenuAlign,
  MenuOpenChangeDetails,
  MenuOpenChangeReason,
  MenuSide,
  MenuValueChangeDetails,
} from './menuContext'
export type {
  CheckableItemState,
  ItemState,
  MenuArrowProps,
  MenuCheckboxItemProps,
  MenuGroupProps,
  MenuItemIconProps,
  MenuItemSubtitleProps,
  MenuItemIndicatorProps,
  MenuItemProps,
  MenuPopupProps,
  MenuRadioGroupProps,
  MenuRadioItemProps,
  MenuRootProps,
  MenuSubmenuRootProps,
  MenuSubmenuTriggerProps,
  MenuTriggerProps,
  PopupState,
  SubmenuTriggerState,
  TriggerState,
} from './menuTypes'

// web: a button with popovertarget opens the popover engine's element with
// role="menu"; this file owns menu semantics (roles, roving highlight,
// typeahead, selection) and the conventions in parts.ts.
function inlineArrow(
  { key, currentTarget }: KeyboardEvent<HTMLElement>,
  menu: MenuContextValue,
) {
  if (key !== 'ArrowLeft' && key !== 'ArrowRight') return 0
  const rtl =
    getComputedStyle(menu.directionSource.current ?? currentTarget).direction === 'rtl'
  return (key === 'ArrowRight') !== rtl ? 1 : -1
}

const ITEM_SELECTOR = '[role^="menuitem"]:not([aria-disabled="true"])'
// a trigger pressed while its menu was open: the press's light dismiss closes the menu, so
// the click that follows must not open it again
const pressesOnOpenMenu = new WeakSet<EventTarget>()

// the menu a submenu opens from
const ParentMenuContext = createContext<MenuContextValue | null>(null)

// the popup's own items, without those of a submenu inside it
function items(popup: HTMLElement) {
  return Array.from(popup.querySelectorAll<HTMLElement>(ITEM_SELECTOR)).filter(
    (item) => item.closest('[role="menu"]') === popup,
  )
}

// the engine behind Root and SubmenuRoot, with where focus lands on open
function useMenuEngine(
  {
    open: openProp,
    defaultOpen,
    onOpenChange,
    onOpenChangeComplete,
    presentation,
  }: Omit<MenuRootProps, 'children'>,
  parent?: MenuContextValue,
): MenuContextValue {
  // a default open state makes the menu hold its own, so it mounts open
  const [ownOpen, setOwnOpen] = useState(defaultOpen ?? false)
  const open = openProp ?? (defaultOpen === undefined ? undefined : ownOpen)
  // a submenu presents as its menu does
  const ownSheet = useSheetPresentation(presentation)
  const sheet = parent ? parent.sheet : ownSheet
  const openFocus = useRef<OpenFocus>('popup')
  const [submenu] = useState(createSubmenuSlot)
  const [typeahead] = useState(createTypeahead)
  const [commandTarget, setCommandTarget] = useState<Element | null>()
  const engine = usePopoverEngine<MenuOpenChangeReason>({
    open,
    openReason: 'trigger-press',
    dismissReason: 'outside-press',
    sheet,
    onOpenChange: (next, details) => {
      onOpenChange?.(next, details)
      if (details.canceled) return
      if (openProp === undefined) setOwnOpen(next)
      const active = document.activeElement
      setCommandTarget((previous) => (next ? (previous ?? active) : undefined))
    },
    onOpenChangeComplete,
    focusOnOpen: (element) => {
      const list = items(element)
      const target =
        openFocus.current === 'first'
          ? list[0]
          : openFocus.current === 'last'
            ? list.at(-1)
            : openFocus.current === 'popup'
              ? element
              : undefined
      // this runs after the items are shown, so one may already have focus.
      if (!element.contains(document.activeElement))
        target?.focus({ preventScroll: true })
      openFocus.current = 'popup'
    },
  })
  const popupElement = useRef<HTMLElement | null>(null)
  const popupRef = useMergedRefs(engine.popupRef, popupElement)
  const closeAll = parent?.closeAll
  const directionSource = parent?.directionSource ?? engine.triggerRef
  return useMemo<MenuContextValue>(
    () => ({
      ...engine,
      popupRef,
      popupElement,
      commandTarget,
      setCommandTarget,
      directionSource,
      setPending: (reason, event, focus) => {
        if (focus) openFocus.current = focus
        engine.setPending(reason, event)
      },
      show: (reason, event, focus) => {
        openFocus.current = focus
        engine.show(reason, event)
      },
      // a submenu closes first, so it reports the same reason as its root
      closeAll: closeAll
        ? (reason, event) => {
            engine.close(reason, event)
            closeAll(reason, event)
          }
        : engine.close,
      submenu,
      typeahead,
      nested: closeAll !== undefined,
    }),
    [
      engine,
      popupRef,
      popupElement,
      closeAll,
      submenu,
      typeahead,
      commandTarget,
      directionSource,
    ],
  )
}

function createSubmenuSlot(): SubmenuSlot {
  let current: { triggerId: string; close: () => void } | undefined
  let heading: ((x: number, y: number, t: number) => boolean) | undefined
  const rest = createTimer()
  const land = () => {
    heading = undefined
    rest.cancel()
  }
  return {
    open: (triggerId, close) => {
      const entry = { triggerId, close }
      current = entry
      return () => {
        land()
        if (current === entry) current = undefined
      }
    },
    closeOthers: (triggerId) => {
      if (current && current.triggerId !== triggerId) current.close()
    },
    // a pointer that leaves the trigger and rests short of the submenu closes it
    aim: (test) => {
      heading = test
      rest.start(() => {
        land()
        current?.close()
      }, AIM_REST_MS)
    },
    aiming: (x, y, t, onRest) => {
      if (!heading) return false
      if (!heading(x, y, t)) {
        land()
        return false
      }
      rest.start(() => {
        land()
        onRest()
      }, AIM_REST_MS)
      return true
    },
    isAiming: () => heading !== undefined,
    land,
  }
}

export function Root({ actionsRef, children, ...props }: MenuRootProps) {
  const menu = useMenuEngine(props)
  const { show, close, open, triggerId } = menu
  const bar = use(MenubarContext)
  useLayoutEffect(
    () => bar?.register(triggerId, { show, close }),
    [bar, triggerId, show, close],
  )
  useLayoutEffect(() => bar?.opened(triggerId, open), [bar, triggerId, open])
  useImperativeHandle(
    actionsRef,
    () => ({ close: () => close('imperative-action', undefined) }),
    [close],
  )
  return <MenuContext value={menu}>{children}</MenuContext>
}

// a disabled trigger stays focusable so focus can return to it after a choice
// that disables it.
// in a Menubar it is one of the bar's items, the arrows across the bar roving
// between triggers and the arrow into the menu opening it
export function Trigger({
  disabled: disabledProp = false,
  id,
  ...props
}: MenuTriggerProps) {
  const menu = useMenu()
  const { setTriggerId } = menu
  useLayoutEffect(() => setTriggerId(id), [id, setTriggerId])
  const bar = use(MenubarContext)
  const roving = use(RovingContext)
  const barItem = useRovingItem(bar ? roving : null, {
    focusable: true,
    preferred: false,
  })
  const triggerRef = useMergedRefs(menu.triggerRef, barItem.ref)
  const disabled = disabledProp || (bar?.disabled ?? false)
  const openKeys =
    bar?.orientation === 'vertical' ? ['ArrowRight'] : ['ArrowDown', 'ArrowUp']
  // set from the press that opened the menu on its way down until its click
  const pressOpened = useFlag()
  const state = { open: menu.open, disabled }
  return renderPart(
    'button',
    state,
    {
      ...stateAttributes({ popupOpen: menu.open, disabled }),
      ref: triggerRef,
      id: id ?? menu.triggerId,
      type: 'button',
      role: bar ? 'menuitem' : undefined,
      tabIndex: barItem.tabIndex,
      onFocus: barItem.onFocus,
      popoverTarget: disabled ? undefined : menu.popupId,
      'aria-haspopup': 'menu',
      'aria-expanded': menu.open,
      'aria-controls': menu.popupId,
      'aria-disabled': disabled || undefined,
      style: { anchorName: menu.anchorName },
      onPointerDown: (event: PointerEvent<HTMLElement>) => {
        if (menu.open) pressesOnOpenMenu.add(event.currentTarget)
        else pressesOnOpenMenu.delete(event.currentTarget)
        if (!disabled && !menu.open) menu.setCommandTarget(document.activeElement)
        if (
          disabled ||
          menu.open ||
          menu.sheet ||
          event.button !== 0 ||
          event.pointerType === 'touch' ||
          // the browser light-dismisses a popover on the pointerup of a press whose trigger
          // is not its invoker, so a rendered span or div opens on click instead
          !(event.currentTarget instanceof HTMLButtonElement)
        ) {
          return
        }
        pressOpened.set(true)
        menu.show('trigger-press', event, 'popup')
        followPress(
          event,
          event.currentTarget,
          () => document.getElementById(menu.popupId),
          {
            item: ITEM_SELECTOR,
            pick: (item) => item.click(),
            cancel: () => menu.close('cancel-open', undefined),
            released: () => setTimeout(() => pressOpened.set(false)),
          },
        )
      },
      onClick: (event) => {
        if (pressOpened.take()) {
          event.preventDefault()
          return
        }
        // WebKit light-dismisses before click even on a <button popovertarget>; block reopen
        if (pressesOnOpenMenu.delete(event.currentTarget)) {
          event.preventDefault()
          if (menu.open) menu.close('trigger-press', event)
          return
        }
        // a sheet has no popover for the button to toggle
        if (menu.sheet) {
          if (!disabled)
            menu.show('trigger-press', event, event.detail === 0 ? 'first' : 'popup')
          return
        }
        // only a <button> invokes its popovertarget, so a rendered span or div opens itself
        if (!(event.currentTarget instanceof HTMLButtonElement)) {
          if (!disabled && !menu.open)
            menu.show('trigger-press', event, event.detail === 0 ? 'first' : 'popup')
          return
        }
        menu.setPending('trigger-press', event, event.detail === 0 ? 'first' : 'popup')
      },
      onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
        if (menu.open) {
          if (event.key === 'Escape') menu.setPending('escape-key', event)
          return
        }
        if (disabled || !openKeys.includes(event.key)) return
        event.preventDefault()
        menu.show('trigger-press', event, event.key === 'ArrowUp' ? 'last' : 'first')
      },
      onPointerEnter: (event: PointerEvent<HTMLElement>) => {
        if (bar && !disabled && event.pointerType === 'mouse') {
          bar.switchTo(menu.triggerId, event)
        }
      },
      onPointerMove: (event: PointerEvent<HTMLElement>) => {
        if (bar && !disabled && event.pointerType === 'mouse') {
          bar.switchTo(menu.triggerId, event)
        }
      },
      onPointerLeave: (event: PointerEvent<HTMLElement>) => {
        if (!bar || event.pointerType !== 'mouse') return
        const popup = menu.open ? document.getElementById(menu.popupId) : null
        const { clientX: x, clientY: y, timeStamp } = event
        bar.leave(popup ? aimAt({ x, y, timeStamp }, popup) : undefined)
      },
    },
    props,
    'menu.trigger',
  )
}

// a submenu's popup opens beside its trigger, and keeps cascading the way its
// parent went once that one had to open toward the start, as macOS menus do
export function Popup({
  id,
  side,
  align,
  sideOffset,
  alignOffset,
  collisionPadding,
  ...props
}: MenuPopupProps) {
  const menu = useMenu()
  const { setPopupId } = menu
  useLayoutEffect(() => setPopupId(id), [id, setPopupId])
  const parent = use(ParentMenuContext)
  const bar = use(MenubarContext)
  const { typeahead } = menu
  const pages = use(SheetPagesContext)
  const [pagesHost, setPagesHost] = useState<HTMLElement | null>(null)
  const state: PopupState = {
    open: menu.open,
    side: menu.side,
    align: menu.align,
  }
  const onKeyDown = (event: KeyboardEvent<HTMLElement>) => {
    // a submenu's keys are its own popup's
    if (
      event.target instanceof Element &&
      event.target.closest('[role="menu"]') !== event.currentTarget
    ) {
      return
    }
    const across = inlineArrow(event, menu)
    if (menu.nested && across === -1) {
      event.preventDefault()
      document.getElementById(menu.triggerId)?.focus({ preventScroll: true })
      menu.close('list-navigation', event)
      return
    }
    if (bar?.orientation === 'horizontal' && !menu.nested && across) {
      if (event.defaultPrevented) return
      event.preventDefault()
      bar.step(menu.triggerId, across, event)
      return
    }
    const list = items(event.currentTarget)
    const index = list.findIndex((item) => item === document.activeElement)
    const moved = listIndex(event.key, list.length, index, {
      loop: true,
      page: pageSize(event.currentTarget, list[0]),
    })
    if (moved !== undefined) {
      event.preventDefault()
      list[moved]?.focus()
    } else if (event.key === 'Escape') menu.setPending('escape-key', event)
    else if (event.key === 'Tab') {
      // tab leaves the whole menu for the control after (or before) its root
      // trigger. focus moves before the close, which would hand it back
      event.preventDefault()
      const next = tabbableBeside(
        menu.directionSource.current,
        event.currentTarget,
        event.shiftKey,
      )
      next?.focus()
      menu.closeAll('focus-out', event)
    } else if (isTypeaheadKey(event)) {
      const match = typeahead.match(
        event.key,
        event.timeStamp,
        list.map((item) => item.dataset.label ?? item.textContent ?? ''),
        index,
      )
      if (match !== undefined) {
        event.preventDefault()
        list[match]?.focus()
      }
    }
  }
  const own = {
    ref: menu.popupRef,
    id: id ?? menu.popupId,
    role: 'menu',
    tabIndex: -1,
    'aria-labelledby': menu.triggerId,
    onKeyDown,
  }
  if (menu.sheet && !menu.nested)
    return (
      <PopupSheet
        engine={menu}
        dismiss={{ 'outside-press': 'outside-press', 'escape-key': 'escape-key' }}
      >
        <SheetPagesContext value={pagesHost}>
          {renderPart(
            'div',
            state,
            {
              ...stateAttributes({ open: menu.open, presentation: 'sheet' }),
              ...own,
              'data-one-sheet-page': '',
            },
            props,
            'menu.popup',
          )}
          <div data-one-sheet-pages="" ref={setPagesHost} />
        </SheetPagesContext>
      </PopupSheet>
    )
  // a submenu in a sheet is a page over its menu's, with a row back to it
  if (menu.sheet) {
    if (!menu.open || !pages) return null
    return createPortal(
      renderPart(
        'div',
        state,
        {
          ...stateAttributes({ open: true, presentation: 'sheet' }),
          ...own,
          'data-one-sheet-page': '',
        },
        { ...props, children: [<BackRow key="back" />, props.children] },
        'menu.popup',
      ),
      pages,
    )
  }
  return renderPart(
    'div',
    state,
    {
      ...stateAttributes(popupStateAttributes(menu)),
      ...own,
      popover: 'auto',
      onPointerEnter: () => parent?.submenu.land(),
      style: {
        ...placementStyle(menu.anchorName, {
          side:
            side ??
            (menu.nested
              ? parent?.side === 'inline-start'
                ? 'inline-start'
                : 'inline-end'
              : 'bottom'),
          align: align ?? (menu.nested && parent?.side === 'top' ? 'end' : 'start'),
          sideOffset: sideOffset ?? (menu.nested ? 0 : 4),
          alignOffset,
          collisionPadding,
        }),
        // open on the roomier side (for both root menus and submenus near the bottom edge)
        positionTryOrder: 'most-height',
        maxHeight: menu.nested
          ? `calc(100% - ${2 * ((collisionPadding ?? 5) + Math.abs(alignOffset ?? 0)) + 16}px)`
          : `calc(100% - ${(sideOffset ?? 4) + 8}px)`,
        overflowY: 'auto',
        overscrollBehavior: 'contain',
      },
      onKeyDown,
    },
    props,
    'menu.popup',
  )
}

// where a sheet menu's submenus open as pages
const SheetPagesContext = createContext<HTMLElement | null>(null)

// a sheet submenu's first row, named for the row that opened it, goes back
function BackRow() {
  const menu = useMenu()
  const [title, setTitle] = useState('')
  useLayoutEffect(() => {
    const trigger = document.getElementById(menu.triggerId)
    setTitle(trigger?.dataset.label ?? trigger?.textContent?.trim() ?? '')
  }, [menu.triggerId])
  const item = useItemBehavior(menu, false, undefined, (event) => {
    menu.close('list-navigation', event)
    requestAnimationFrame(() =>
      document.getElementById(menu.triggerId)?.focus({ preventScroll: true }),
    )
  })
  return renderPart(
    'div',
    { highlighted: item.highlighted, disabled: false, destructive: false },
    {
      ...item.props,
      ...stateAttributes({ back: true }),
      role: 'menuitem',
      'data-label': title,
      children: (
        <>
          <svg width="8" height="12" viewBox="0 0 8 12" aria-hidden>
            <path d="M7 1L2 6l5 5" fill="none" stroke="currentColor" strokeWidth="1.8" />
          </svg>
          {title}
        </>
      ),
    },
    {},
    'menu.item',
  )
}

const GroupContext = createContext<string | undefined>(undefined)

export function Arrow(props: MenuArrowProps) {
  const menu = useMenu()
  const setArrow = usePopupArrow({
    open: menu.open,
    activeId: menu.triggerId,
    side: menu.side,
    popupElement: menu.popupElement,
    triggerRef: menu.triggerRef,
  })
  const state: PopupState = { open: menu.open, side: menu.side, align: menu.align }
  // a sheet points at nothing
  if (menu.sheet) return null
  return renderPart(
    'span',
    state,
    {
      ...stateAttributes({ side: menu.side, align: menu.align }),
      ref: setArrow,
      style: { position: 'absolute', pointerEvents: 'none', rotate: '45deg' },
      'aria-hidden': true,
    },
    props,
    'menu.arrow',
  )
}

export function Group(props: MenuGroupProps) {
  const labelId = useId()
  return (
    <GroupContext value={labelId}>
      {renderPart(
        'div',
        {},
        { role: 'group', 'aria-labelledby': labelId },
        props,
        'menu.group',
      )}
    </GroupContext>
  )
}

// an ItemSubtitle inside a GroupLabel is its second line
const GroupLabelContext = createContext(false)

export function GroupLabel(props: MenuGroupProps) {
  const id = use(GroupContext)
  return (
    <GroupLabelContext value>
      {renderPart('div', {}, { id }, props, 'menu.group-label')}
    </GroupLabelContext>
  )
}

export function Separator(props: MenuGroupProps) {
  return renderPart(
    'div',
    {},
    { role: 'separator', 'aria-orientation': 'horizontal' },
    props,
    'menu.separator',
  )
}

type RadioGroupContextValue = {
  value: string | undefined
  onValueChange: (value: string, details: MenuValueChangeDetails) => void
}

const RadioGroupContext = createContext<RadioGroupContextValue | null>(null)

export function RadioGroup({ value, onValueChange, ...props }: MenuRadioGroupProps) {
  const context = useMemo(() => ({ value, onValueChange }), [value, onValueChange])
  return (
    <RadioGroupContext value={context}>
      {renderPart('div', {}, { role: 'group' }, props, 'menu.radio-group')}
    </RadioGroupContext>
  )
}

// the behavior every item shares: roving highlight that follows the pointer,
// and Enter or Space selecting like a click
// a disabled item runs none of the caller's press handlers either
function enabled<Props extends { onClick?: unknown; onKeyDown?: unknown }>(
  props: Props,
  disabled: boolean,
) {
  if (!disabled) return props
  const { onClick: _click, onKeyDown: _key, ...rest } = props
  return rest
}

function useItemBehavior(
  menu: MenuContextValue,
  disabled: boolean,
  ref: Ref<HTMLElement> | undefined,
  select: (event: SyntheticEvent) => void,
  // the submenu this item opens, which its own focus leaves open
  submenuTriggerId?: string,
  onPointerFocus?: () => void,
) {
  const [highlighted, setHighlighted] = useState(false)
  const element = useRef<HTMLElement | null>(null)
  const mergedRef = useMergedRefs(element, ref)
  const pointerFocus = (mouse: boolean) => {
    element.current?.focus({ preventScroll: true })
    if (mouse) onPointerFocus?.()
  }
  return {
    highlighted,
    props: {
      ...controlAttributes,
      ...stateAttributes({ highlighted, disabled }),
      ref: mergedRef,
      tabIndex: -1,
      'aria-disabled': disabled || undefined,
      onFocus: () => {
        setHighlighted(true)
        menu.submenu.closeOthers(submenuTriggerId)
      },
      onBlur: () => setHighlighted(false),
      onPointerMove: (event: PointerEvent<HTMLElement>) => {
        if (
          disabled ||
          event.pointerType === 'touch' ||
          document.activeElement === element.current
        )
          return
        const { clientX, clientY, timeStamp } = event
        const mouse = event.pointerType === 'mouse'
        if (menu.submenu.aiming(clientX, clientY, timeStamp, () => pointerFocus(mouse)))
          return
        pointerFocus(mouse)
      },
      onPointerLeave: (event: SyntheticEvent<HTMLElement>) => {
        if (document.activeElement === element.current) {
          event.currentTarget
            .closest<HTMLElement>('[role="menu"]')
            ?.focus({ preventScroll: true })
        }
      },
      onClick: (event: SyntheticEvent) => {
        if (!disabled) select(event)
      },
      // a key clicks the item, as Base UI's do, so the caller's onClick runs too
      onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
        if (event.key !== 'Enter' && event.key !== ' ') return
        // a Space inside a typed search is part of it, which the popup takes
        if (event.key === ' ' && menu.typeahead.typing(event.timeStamp)) return
        event.preventDefault()
        if (!disabled) event.currentTarget.click()
      },
    },
  }
}

export function Item({
  disabled: disabledProp = false,
  closeOnClick = true,
  label,
  destructive = false,
  ref,
  command,
  children,
  ...props
}: MenuItemProps) {
  const menu = useMenu()
  const action = useCommandState(command, menu.open ? menu.commandTarget : undefined)
  const run = useCommandAction()
  const disabled = disabledProp || (!!command && !action?.enabled)
  const item = useItemBehavior(menu, disabled, ref, (event) => {
    if (command && !run(command, menu.commandTarget)) return
    if (closeOnClick) menu.closeAll('item-press', event)
  })
  const state = { highlighted: item.highlighted, disabled, destructive }
  const shortcut = action?.shortcut
  return renderPart(
    'div',
    state,
    {
      ...item.props,
      ...stateAttributes({ destructive }),
      role: action?.checked === undefined ? 'menuitem' : 'menuitemcheckbox',
      'aria-checked': action?.checked,
      'aria-keyshortcuts': shortcut && shortcutLabel(shortcut),
      'data-label': label ?? action?.label,
    },
    enabled(
      {
        ...props,
        children: (
          <>
            {children ?? label ?? action?.label}
            {shortcut &&
              renderPart(
                'span',
                {},
                { 'aria-hidden': true },
                { children: readShortcutText(shortcut) },
                'menu.item-shortcut',
              )}
          </>
        ),
      },
      disabled,
    ),
    'menu.item',
  )
}

// a menu inside a menu: its trigger is an item of the parent menu, its Popup
// opens beside that item, and choosing one of its items closes every menu
export function SubmenuRoot({ children, ...props }: MenuSubmenuRootProps) {
  const parent = useMenu()
  const menu = useMenuEngine(props, parent)
  const { open, close, triggerId } = menu
  const { submenu } = parent
  useLayoutEffect(() => {
    if (!open) return
    return submenu.open(triggerId, () => close('focus-out', undefined))
  }, [open, close, triggerId, submenu])
  return (
    <ParentMenuContext value={parent}>
      <MenuContext value={menu}>{children}</MenuContext>
    </ParentMenuContext>
  )
}

// base ui's submenu trigger opens after the pointer rests on it for 100ms
const SUBMENU_HOVER_MS = 100

export function SubmenuTrigger({
  id,
  disabled = false,
  label,
  ref,
  ...props
}: MenuSubmenuTriggerProps) {
  const parent = use(ParentMenuContext)
  if (!parent) throw new Error('Menu.SubmenuTrigger must be inside Menu.SubmenuRoot')
  const menu = useMenu()
  const { setTriggerId } = menu
  useLayoutEffect(() => setTriggerId(id), [id, setTriggerId])
  const [hover] = useState(createTimer)
  useEffect(() => hover.cancel, [hover])
  const triggerRef = useMergedRefs(ref, menu.triggerRef)
  // a key that opens the submenu moves focus into it, even when hover opened it
  const enter = (reason: MenuOpenChangeReason, event: SyntheticEvent) => {
    const popup = document.getElementById(menu.popupId)
    if (menu.open && popup) items(popup)[0]?.focus()
    else menu.show(reason, event, 'first')
  }
  // a sheet's submenu is a page, opened by a press alone
  const hoverOpen = () => {
    if (!menu.sheet)
      hover.start(() => menu.show('trigger-hover', undefined, 'none'), SUBMENU_HOVER_MS)
  }
  const item = useItemBehavior(
    parent,
    disabled,
    triggerRef,
    (event) => {
      if (pressesOnOpenMenu.delete(event.currentTarget))
        menu.close('trigger-press', event)
      else menu.show('trigger-press', event, menu.sheet ? 'popup' : 'none')
    },
    id ?? menu.triggerId,
    hoverOpen,
  )
  const state: SubmenuTriggerState = {
    open: menu.open,
    highlighted: item.highlighted,
    disabled,
  }
  return renderPart(
    'div',
    state,
    {
      ...item.props,
      ...stateAttributes({ popupOpen: menu.open }),
      id: id ?? menu.triggerId,
      role: 'menuitem',
      'aria-haspopup': 'menu',
      'aria-expanded': menu.open,
      'aria-controls': menu.popupId,
      'data-label': label,
      style: { anchorName: menu.anchorName },
      onPointerDown: (event: PointerEvent<HTMLElement>) => {
        // a second tap closes the submenu. a mouse had it open by hovering, so its press keeps it
        if (menu.open && event.pointerType !== 'mouse')
          pressesOnOpenMenu.add(event.currentTarget)
        else pressesOnOpenMenu.delete(event.currentTarget)
      },
      onPointerEnter: (event: PointerEvent<HTMLElement>) => {
        if (menu.open) parent.submenu.land()
        // a finger opens a submenu by its tap alone: resting would open it mid-press
        if (event.pointerType !== 'mouse') return
        // an item crossed on the way into another submenu opens only if the pointer rests on it
        if (!disabled && !parent.submenu.isAiming()) hoverOpen()
      },
      onPointerLeave: (event: PointerEvent<HTMLElement>) => {
        hover.cancel()
        const popup = document.getElementById(menu.popupId)
        if (!menu.open || !popup) {
          item.props.onPointerLeave(event)
          return
        }
        const { clientX: x, clientY: y, timeStamp } = event
        parent.submenu.aim(aimAt({ x, y, timeStamp }, popup))
      },
      onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
        if (!disabled && inlineArrow(event, menu) === 1) {
          event.preventDefault()
          enter('list-navigation', event)
          return
        }
        // Enter or Space opens the submenu with focus on its first item, as
        // the arrow does; a sheet's submenu is a page, entered like a press
        const press =
          event.key === 'Enter' ||
          (event.key === ' ' && !parent.typeahead.typing(event.timeStamp))
        if (press && !menu.sheet) {
          event.preventDefault()
          if (!disabled) enter('trigger-press', event)
          return
        }
        item.props.onKeyDown(event)
      },
    },
    enabled(props, disabled),
    'menu.item',
  )
}

const CheckableItemContext = createContext<CheckableItemState | null>(null)

export function CheckboxItem({
  checked,
  onCheckedChange,
  disabled = false,
  closeOnClick = false,
  label,
  ref,
  ...props
}: MenuCheckboxItemProps) {
  const menu = useMenu()
  const item = useItemBehavior(menu, disabled, ref, (event) => {
    const details = changeDetails('item-press', event.nativeEvent)
    onCheckedChange(!checked, details)
    if (closeOnClick && !details.canceled) menu.closeAll('item-press', event)
  })
  const state = useMemo(
    () => ({ checked, highlighted: item.highlighted, disabled }),
    [checked, item.highlighted, disabled],
  )
  return (
    <CheckableItemContext value={state}>
      {renderPart(
        'div',
        state,
        {
          ...item.props,
          ...stateAttributes({ checked, unchecked: !checked }),
          role: 'menuitemcheckbox',
          'aria-checked': checked,
          'data-label': label,
        },
        enabled(props, disabled),
        'menu.item',
      )}
    </CheckableItemContext>
  )
}

export function RadioItem({
  value,
  disabled = false,
  closeOnClick = false,
  label,
  ref,
  ...props
}: MenuRadioItemProps) {
  const menu = useMenu()
  const group = use(RadioGroupContext)
  if (!group) throw new Error('Menu.RadioItem must be inside Menu.RadioGroup')
  const checked = group.value === value
  const item = useItemBehavior(menu, disabled, ref, (event) => {
    const details = changeDetails('item-press', event.nativeEvent)
    group.onValueChange(value, details)
    if (closeOnClick && !details.canceled) menu.closeAll('item-press', event)
  })
  const state = useMemo(
    () => ({ checked, highlighted: item.highlighted, disabled }),
    [checked, item.highlighted, disabled],
  )
  return (
    <CheckableItemContext value={state}>
      {renderPart(
        'div',
        state,
        {
          ...item.props,
          ...stateAttributes({ checked, unchecked: !checked }),
          role: 'menuitemradio',
          'aria-checked': checked,
          'data-label': label,
        },
        enabled(props, disabled),
        'menu.item',
      )}
    </CheckableItemContext>
  )
}

function ItemIndicator(name: string, props: MenuItemIndicatorProps) {
  const state = use(CheckableItemContext)
  if (!state) throw new Error(`Menu.${name}Indicator must be inside Menu.${name}`)
  if (!state.checked) return null
  return renderPart(
    'span',
    state,
    { 'aria-hidden': true, ...stateAttributes({ checked: true }) },
    props,
    'menu.item-indicator',
  )
}

export function ItemIcon({ ios: _ios, ...props }: MenuItemIconProps) {
  return renderPart('span', {}, { 'aria-hidden': true }, props, 'menu.item-icon')
}

export function ItemSubtitle(props: MenuItemSubtitleProps) {
  return renderPart(
    use(GroupLabelContext) ? 'div' : 'span',
    {},
    {},
    props,
    'menu.item-subtitle',
  )
}

export function RadioItemIndicator(props: MenuItemIndicatorProps) {
  return ItemIndicator('RadioItem', props)
}

export function CheckboxItemIndicator(props: MenuItemIndicatorProps) {
  return ItemIndicator('CheckboxItem', props)
}
