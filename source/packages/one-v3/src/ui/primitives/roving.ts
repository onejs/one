import {
  createContext,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type FocusEvent,
  type KeyboardEvent,
} from 'react'
import { listIndex } from './listNavigation'

export type Orientation = 'horizontal' | 'vertical'
// a radio group answers the arrows on both axes
export type RovingOrientation = Orientation | 'both'

// roving focus through a composite laid out in one row or column, as tablists,
// toolbars and toggle groups move: the arrows along the orientation (mirrored
// for right to left text) step between `items`, Home and End jump to the ends.
// returns the item it focused.
export function moveRovingFocus(
  event: {
    key: string
    preventDefault: () => void
    defaultPrevented: boolean
    metaKey: boolean
    ctrlKey: boolean
    altKey: boolean
    shiftKey: boolean
  },
  container: HTMLElement,
  current: HTMLElement,
  items: HTMLElement[],
  { orientation, loop }: { orientation: RovingOrientation; loop: boolean },
): HTMLElement | undefined {
  // a chord is the platform's (Cmd+Arrow to a line's end, Alt+Arrow by word,
  // Shift+Arrow to select), and a key a child took is its own
  if (
    !rovingKeys.has(event.key) ||
    event.defaultPrevented ||
    event.metaKey ||
    event.ctrlKey ||
    event.altKey ||
    event.shiftKey
  )
    return undefined
  const rtl =
    orientation !== 'vertical' && getComputedStyle(container).direction === 'rtl'
  const forward = rtl ? 'ArrowLeft' : 'ArrowRight'
  const back = rtl ? 'ArrowRight' : 'ArrowLeft'
  const next =
    orientation === 'vertical'
      ? ['ArrowDown']
      : orientation === 'horizontal'
        ? [forward]
        : ['ArrowDown', forward]
  const previous =
    orientation === 'vertical'
      ? ['ArrowUp']
      : orientation === 'horizontal'
        ? [back]
        : ['ArrowUp', back]
  const key = next.includes(event.key)
    ? 'ArrowDown'
    : previous.includes(event.key)
      ? 'ArrowUp'
      : event.key === 'Home' || event.key === 'End'
        ? event.key
        : undefined
  if (!key) return undefined
  const index = listIndex(key, items.length, items.indexOf(current), { loop })
  if (index === undefined) return undefined
  event.preventDefault()
  items[index].focus()
  return items[index]
}

// an item of a roving group: `focusable` items take arrow focus, and the
// `preferred` one (a selected tab) is the tab stop until another is focused
export type RovingItem = { focusable: boolean; preferred: boolean }

export type RovingGroup = {
  orientation: RovingOrientation
  tabbable: HTMLElement | null
  register: (element: HTMLElement, item: RovingItem) => () => void
  focused: (element: HTMLElement) => void
  // the container's handlers; onKeyDown returns the item it focused
  onKeyDown: (event: KeyboardEvent<HTMLElement>) => HTMLElement | undefined
  onBlur: (event: FocusEvent<HTMLElement>) => void
}

// the innermost roving group; a composite inside another joins it, as a
// toggle group in a toolbar does
export const RovingContext = createContext<RovingGroup | null>(null)

const rovingKeys = new Set([
  'ArrowUp',
  'ArrowDown',
  'ArrowLeft',
  'ArrowRight',
  'Home',
  'End',
])

// Node.DOCUMENT_POSITION_FOLLOWING, a constant rather than the global, which the
// ios core does not define
const FOLLOWING = 4

export function documentOrder(a: HTMLElement, b: HTMLElement) {
  return a.compareDocumentPosition(b) & FOLLOWING ? -1 : 1
}

// a text input keeps the arrows that move its caret until the caret is at the
// end it points past
function caretKeeps(target: HTMLElement, key: string) {
  if (!(target instanceof HTMLInputElement)) return false
  const { selectionStart, selectionEnd, value } = target
  // a number or date field has no caret to read; it keeps only the arrows that
  // step its value, so the others still leave it
  if (selectionStart === null) return key === 'ArrowUp' || key === 'ArrowDown'
  if (key === 'Home' || key === 'End') return true
  if (selectionStart !== selectionEnd) return true
  const rtl = getComputedStyle(target).direction === 'rtl'
  const back = rtl ? 'ArrowRight' : 'ArrowLeft'
  const forward = rtl ? 'ArrowLeft' : 'ArrowRight'
  if (key === back) return selectionStart > 0
  if (key === forward) return selectionStart < value.length
  return false
}

// one tab stop for the whole composite (WAI-ARIA's roving tabindex): the last
// focused item, or the preferred or first focusable one. `remember: false`
// returns the stop to the preferred item whenever focus leaves, as tablists do.
export function useRovingGroup({
  orientation,
  loop,
  remember,
}: {
  orientation: RovingOrientation
  loop: boolean
  remember: boolean
}): RovingGroup {
  const [items] = useState(() => new Map<HTMLElement, RovingItem>())
  const [version, setVersion] = useState(0)
  const [current, setCurrent] = useState<HTMLElement | null>(null)
  const [tabbable, setTabbable] = useState<HTMLElement | null>(null)
  const latest = useRef({ orientation, loop, remember })
  useLayoutEffect(() => {
    latest.current = { orientation, loop, remember }
  })
  const [stable] = useState(() => {
    const focusable = () =>
      [...items]
        .filter(([, item]) => item.focusable)
        .map(([element]) => element)
        .sort(documentOrder)
    return {
      focusable,
      register: (element: HTMLElement, item: RovingItem) => {
        items.set(element, item)
        setVersion((count) => count + 1)
        return () => {
          items.delete(element)
          setVersion((count) => count + 1)
        }
      },
      focused: (element: HTMLElement) => setCurrent(element),
      onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
        const target = [...items.keys()].find((element) => element === event.target)
        if (!target || !rovingKeys.has(event.key) || caretKeeps(target, event.key))
          return undefined
        const { orientation, loop } = latest.current
        return moveRovingFocus(event, event.currentTarget, target, focusable(), {
          orientation,
          loop,
        })
      },
      onBlur: (event: FocusEvent<HTMLElement>) => {
        if (latest.current.remember) return
        if (!event.currentTarget.contains(event.relatedTarget)) setCurrent(null)
      },
    }
  })
  useLayoutEffect(() => {
    const focusable = stable.focusable()
    setTabbable(
      current && focusable.includes(current)
        ? current
        : (focusable.find((element) => items.get(element)?.preferred) ??
            focusable[0] ??
            null),
    )
  }, [stable, items, current, version])
  return useMemo(
    () => ({
      orientation,
      tabbable,
      register: stable.register,
      focused: stable.focused,
      onKeyDown: stable.onKeyDown,
      onBlur: stable.onBlur,
    }),
    [orientation, tabbable, stable],
  )
}

// an item's props for its group: its ref, its place in the tab order and the
// focus that makes it the stop. outside a group it is left alone.
export function useRovingItem(group: RovingGroup | null, item: RovingItem) {
  const [element, setElement] = useState<HTMLElement | null>(null)
  const register = group?.register
  const { focusable, preferred } = item
  useLayoutEffect(() => {
    if (!element || !register) return undefined
    return register(element, { focusable, preferred })
  }, [element, register, focusable, preferred])
  if (!group) return { ref: setElement }
  return {
    ref: setElement,
    tabIndex: element !== null && group.tabbable === element ? 0 : -1,
    onFocus: () => {
      if (element) group.focused(element)
    },
  }
}
