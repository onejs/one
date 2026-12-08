import { use, useLayoutEffect, useRef, useState, type ReactElement } from 'react'
import { renderPart, stateAttributes, type PartProps } from './parts'
import {
  focusAmong,
  focusLeftBehind,
  focusTarget,
  tabbables,
  type FocusDirection,
} from './primitives/focus'
import {
  RovingContext,
  useRovingGroup,
  useRovingItem,
  type RovingOrientation,
} from './primitives/roving'

// UI.Focus, over the web's focus contract so the same code runs wherever the
// core owns focus. a Scope is a non-modal dialog's focus: Tab wraps inside it
// while the rest of the page stays usable, as Radix and Tamagui's trapped,
// looping FocusScope. a Group is the one-stop arrow navigation of One UI's
// tabs and toolbars, which a Toggle inside joins

export type FocusScopeState = { contain: boolean }
export type FocusScopeProps = PartProps<FocusScopeState> & {
  // Tab and Shift+Tab wrap between the scope's first and last stops
  contain?: boolean
  // on unmount, focus left inside or dropped to the page returns to what had it at mount
  restore?: boolean
  // on mount, focus moves to the first stop inside, or the scope itself
  autoFocus?: boolean
}

export function Scope({
  contain = false,
  restore = false,
  autoFocus = false,
  ...props
}: FocusScopeProps): ReactElement {
  const [node, setNode] = useState<HTMLElement | null>(null)
  const restoring = useRef(restore)
  const mountFocus = useRef(autoFocus)
  useLayoutEffect(() => {
    restoring.current = restore
  })
  useLayoutEffect(() => {
    if (!node) return undefined
    const previous = document.activeElement
    if (mountFocus.current && !node.contains(previous)) {
      ;(focusTarget(node) ?? node).focus()
    }
    return () => {
      if (restoring.current && previous instanceof HTMLElement && focusLeftBehind(node))
        previous.focus()
    }
  }, [node])
  return renderPart(
    'div',
    { contain },
    {
      ...stateAttributes({ contain }),
      ref: setNode,
      tabIndex: -1,
      onKeyDown: contain
        ? (event) => {
            if (event.key !== 'Tab' || event.defaultPrevented) return
            if (event.altKey || event.ctrlKey || event.metaKey) return
            event.preventDefault()
            focusAmong(
              tabbables(event.currentTarget),
              event.shiftKey ? 'previous' : 'next',
              true,
            )
          }
        : undefined,
    },
    props,
  )
}

export type FocusGroupState = { orientation: RovingOrientation }
export type FocusGroupProps = PartProps<FocusGroupState> & {
  // the arrows that move along it; 'both' answers all four, as a radio group does
  orientation?: RovingOrientation
  // the arrows wrap from one end to the other
  loop?: boolean
}

export function Group({
  orientation = 'horizontal',
  loop = true,
  ...props
}: FocusGroupProps): ReactElement {
  const group = useRovingGroup({ orientation, loop, remember: true })
  return (
    <RovingContext value={group}>
      {renderPart(
        'div',
        { orientation },
        {
          ...stateAttributes({ orientation }),
          onKeyDown: group.onKeyDown,
          onBlur: group.onBlur,
        },
        props,
      )}
    </RovingContext>
  )
}

export type FocusItemState = { disabled: boolean }
export type FocusItemProps = PartProps<FocusItemState> & {
  // the arrows pass over it
  disabled?: boolean
}

export function Item({ disabled = false, ...props }: FocusItemProps): ReactElement {
  const group = use(RovingContext)
  if (!group) throw new Error('Focus.Item must be inside Focus.Group')
  const item = useRovingItem(group, { focusable: !disabled, preferred: false })
  return renderPart(
    'div',
    { disabled },
    {
      ...stateAttributes({ disabled }),
      ref: item.ref,
      tabIndex: item.tabIndex,
      onFocus: item.onFocus,
    },
    props,
  )
}

// moves focus among the Tab stops of `within` (the whole page by default), as
// an app's own keys do, j and k in a list. returns what it focused
export function move(
  direction: FocusDirection,
  {
    within,
    loop = false,
  }: { within?: { current: HTMLElement | null }; loop?: boolean } = {},
): HTMLElement | null {
  const root = within ? within.current : document
  return root ? focusAmong(tabbables(root), direction, loop) : null
}
