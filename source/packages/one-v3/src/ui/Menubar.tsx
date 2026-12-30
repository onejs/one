import { useEffect, useMemo, useRef, useState, type ReactElement } from 'react'
import { MenubarContext, type MenubarContextValue } from './menuContext'
import { renderPart, stateAttributes } from './parts'
import { AIM_REST_MS, createTimer, type aimAt } from './primitives/hoverBridge'
import { listIndex } from './primitives/listNavigation'
import { documentOrder, RovingContext, useRovingGroup } from './primitives/roving'
import type { MenubarProps } from './menuTypes'

export type { MenubarProps, MenubarState } from './menuTypes'

// Base UI's Menubar: Menu.Roots in a row with one tab stop, the arrows roving
// between their triggers. once a menu is open, hovering another trigger or an
// arrow from its popup opens that menu in its place

export function Menubar({
  orientation = 'horizontal',
  loopFocus = true,
  disabled = false,
  ...props
}: MenubarProps): ReactElement {
  const group = useRovingGroup({ orientation, loop: loopFocus, remember: true })
  const [hasSubmenuOpen, setHasSubmenuOpen] = useState(false)
  const [menus] = useState(
    () => new Map<string, Parameters<MenubarContextValue['register']>[1]>(),
  )
  const openId = useRef<string | undefined>(undefined)
  const heading = useRef<ReturnType<typeof aimAt> | undefined>(undefined)
  const [rest] = useState(createTimer)
  useEffect(() => rest.cancel, [rest])
  const bar = useMemo<MenubarContextValue>(
    () => ({
      orientation,
      disabled,
      register: (triggerId, menu) => {
        menus.set(triggerId, menu)
        return () => {
          menus.delete(triggerId)
        }
      },
      opened: (triggerId, open) => {
        heading.current = undefined
        rest.cancel()
        if (open) openId.current = triggerId
        else if (openId.current === triggerId) openId.current = undefined
        setHasSubmenuOpen(openId.current !== undefined)
      },
      switchTo: (triggerId, event) => {
        if (disabled) return
        const from = openId.current
        if (from === undefined || from === triggerId) return
        const target = document.getElementById(triggerId)
        if (
          target?.hasAttribute('disabled') ||
          target?.getAttribute('aria-disabled') === 'true'
        )
          return
        const open = () => {
          menus.get(from)?.close('trigger-hover', event)
          menus.get(triggerId)?.show('trigger-hover', event, 'popup')
        }
        // a trigger crossed on the way into the open menu opens only if the pointer rests on it
        if (heading.current?.(event.clientX, event.clientY)) {
          rest.start(open, AIM_REST_MS)
          return
        }
        open()
      },
      leave: (aim) => {
        rest.cancel()
        if (aim) heading.current = aim
      },
      step: (triggerId, by, event) => {
        if (disabled) return
        const triggers = [...menus.keys()]
          .flatMap((id) => document.getElementById(id) ?? [])
          .filter((trigger) => trigger.id === triggerId || !trigger.matches(':disabled'))
          .sort(documentOrder)
        const index = triggers.findIndex((trigger) => trigger.id === triggerId)
        if (index < 0) return
        const next = listIndex(
          by === 1 ? 'ArrowDown' : 'ArrowUp',
          triggers.length,
          index,
          {
            loop: loopFocus,
          },
        )
        const to = next === undefined ? undefined : triggers[next]
        if (!to || to.id === triggerId) return
        to.focus({ preventScroll: true })
        menus.get(triggerId)?.close('list-navigation', event)
        if (to.getAttribute('aria-disabled') !== 'true')
          menus.get(to.id)?.show('list-navigation', event, 'first')
      },
    }),
    [orientation, disabled, loopFocus, menus, rest],
  )
  const state = { orientation, hasSubmenuOpen }
  return (
    <MenubarContext value={bar}>
      <RovingContext value={group}>
        {renderPart(
          'div',
          state,
          {
            ...stateAttributes(state),
            role: 'menubar',
            'aria-orientation': orientation,
            onKeyDown: group.onKeyDown,
            onBlur: group.onBlur,
          },
          props,
          'menubar',
        )}
      </RovingContext>
    </MenubarContext>
  )
}
