import './ui.css'
import {
  useLayoutEffect,
  useRef,
  type KeyboardEvent,
  type MouseEvent,
  type PointerEvent,
  type SyntheticEvent,
} from 'react'
import { useMenu, type MenuContextValue } from './menuContext'
import { RenderPart, stateAttributes, useMergedRefs } from './parts'
import type { ContextMenuTriggerProps } from './menuTypes'

// web: the Menu engine opened from an area instead of a button. a right click,
// or a long press on touch, places a zero-size anchor at the point and opens the
// menu there; every other part is Menu's.

export {
  Root,
  Popup,
  Arrow,
  Item,
  CheckboxItem,
  RadioGroup,
  RadioItem,
  Group,
  GroupLabel,
  Separator,
  RadioItemIndicator,
  CheckboxItemIndicator,
  ItemIcon,
  ItemSubtitle,
  SubmenuRoot,
  SubmenuTrigger,
} from './Menu'
export type {
  MenuActions as ContextMenuActions,
  MenuOpenChangeDetails as ContextMenuOpenChangeDetails,
  MenuValueChangeDetails as ContextMenuValueChangeDetails,
  PopupState,
  ItemState,
  CheckableItemState,
} from './Menu'

export type { ContextMenuTriggerState as TriggerState } from './menuTypes'

// base ui's context menu opens after a 500ms touch hold and lets the finger
// drift 10px first
const LONG_PRESS_MS = 500
const LONG_PRESS_SLOP = 10

export function Trigger({ children, ...props }: ContextMenuTriggerProps) {
  const menu = useMenu()
  const { anchorRef, handlers } = useTriggerBehavior(menu)
  return (
    <RenderPart
      name="context-menu.trigger"
      tag="div"
      state={{ open: menu.open }}
      own={{
        ...stateAttributes({ popupOpen: menu.open }),
        id: menu.triggerId,
        'data-one-context-menu-trigger': '',
        // a behavior-only wrapper adds no layout box; the menu anchors at the press
        style: props.render ? undefined : { display: 'contents' },
        ...handlers,
        children: (
          <>
            {children}
            <span
              ref={anchorRef}
              aria-hidden
              style={{
                position: 'fixed',
                width: 0,
                height: 0,
                pointerEvents: 'none',
                anchorName: menu.anchorName,
              }}
            />
          </>
        ),
      }}
      props={props}
    />
  )
}

// a right click, or a touch held in place, opens the menu at that point
function useTriggerBehavior(menu: MenuContextValue) {
  const { setReturnFocus } = menu
  const anchor = useRef<HTMLElement | null>(null)
  const anchorRef = useMergedRefs(anchor, menu.triggerRef)
  const press = useRef<{
    timer?: number
    x: number
    y: number
    pointerId: number
    release: () => void
  } | null>(null)
  const reopen = useRef<{ outer?: number; inner?: number }>({})

  const cancelLongPress = () => {
    const current = press.current
    if (current?.timer === undefined) return
    clearTimeout(current.timer)
    current.timer = undefined
  }
  const cancelReopen = () => {
    if (reopen.current.outer !== undefined) cancelAnimationFrame(reopen.current.outer)
    if (reopen.current.inner !== undefined) cancelAnimationFrame(reopen.current.inner)
    reopen.current = {}
  }
  useLayoutEffect(
    () => () => {
      press.current?.release()
      cancelReopen()
    },
    [],
  )
  const openAt = (point: { x: number; y: number } | null, event: SyntheticEvent) => {
    cancelReopen()
    if (press.current) menu.holdThroughLift()
    const showAt = () => {
      const at = anchor.current
      if (at) {
        // a fixed box under a transformed or (backdrop-)filtered ancestor is placed
        // against that ancestor, not the viewport, so offset by where 0,0 lands
        at.style.left = '0px'
        at.style.top = '0px'
        const origin = at.getBoundingClientRect()
        at.style.left = point ? `${point.x - origin.left}px` : 'auto'
        at.style.top = point ? `${point.y - origin.top}px` : 'auto'
      }
      menu.show('trigger-press', event, 'popup')
    }
    if (menu.open) {
      // a second point closes the menu and opens it afresh there, as base ui's
      // does. the browser keeps the old point's placement until a frame has
      // observed the menu closed, so it opens two frames later
      menu.close('outside-press', event)
      reopen.current.outer = requestAnimationFrame(() => {
        reopen.current.outer = undefined
        reopen.current.inner = requestAnimationFrame(() => {
          reopen.current.inner = undefined
          showAt()
        })
      })
      return
    }
    const focused = document.activeElement
    setReturnFocus(
      focused instanceof HTMLElement && focused !== document.body ? focused : null,
    )
    showAt()
  }

  return {
    anchorRef,
    handlers: {
      onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
        if (
          event.defaultPrevented ||
          (event.key !== 'ContextMenu' && !(event.shiftKey && event.key === 'F10'))
        )
          return
        event.preventDefault()
        if (event.repeat) return
        cancelLongPress()
        openAt(null, event)
      },
      onContextMenu: (event: MouseEvent<HTMLElement>) => {
        event.preventDefault()
        cancelLongPress()
        openAt({ x: event.clientX, y: event.clientY }, event)
      },
      onPointerDown: (event: PointerEvent<HTMLElement>) => {
        if (press.current) return
        // the press can lift over the menu it opened, outside this trigger
        const { clientX: x, clientY: y, pointerId } = event
        const release = () => {
          cancelLongPress()
          press.current = null
          window.removeEventListener('pointerup', lift, true)
          window.removeEventListener('pointercancel', lift, true)
          window.removeEventListener('blur', release)
        }
        const lift = (event: globalThis.PointerEvent) => {
          if (event.pointerId === pointerId) release()
        }
        press.current = { x, y, pointerId, release }
        window.addEventListener('pointerup', lift, true)
        window.addEventListener('pointercancel', lift, true)
        window.addEventListener('blur', release)
        if (event.pointerType === 'touch') {
          press.current.timer = window.setTimeout(() => {
            cancelLongPress()
            openAt({ x, y }, event)
          }, LONG_PRESS_MS)
        }
      },
      onPointerMove: (event: PointerEvent<HTMLElement>) => {
        const start = press.current
        if (
          start?.timer !== undefined &&
          start.pointerId === event.pointerId &&
          Math.hypot(event.clientX - start.x, event.clientY - start.y) > LONG_PRESS_SLOP
        ) {
          cancelLongPress()
        }
      },
    },
  }
}
