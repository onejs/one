import {
  createContext,
  use,
  useCallback,
  useId,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ReactElement,
} from 'react'
import { mergeRefs, renderPart, stateAttributes, type PartProps } from './parts'
import { changeDetails } from './primitives/changeDetails'
import { useRovingGroup, useRovingItem, type RovingGroup } from './primitives/roving'
import type { CSSProperties } from '../jsx'
import type {
  TabsListProps,
  TabsOrientation,
  TabsPanelProps,
  TabsRootProps,
  TabsState,
  TabsTabProps,
  TabsTabState,
  TabsValueChangeReason,
} from './tabsTypes'

// web: Base UI's parts on the WAI-ARIA tabs pattern. the List is the tablist
// with one tab in the page's tab order, the active one, and the arrows rove
// focus between tabs; Enter, Space or a press selects. the Indicator reads the
// active tab's box from the List as `--active-tab-*` variables, so the app
// slides it with a transition.

export type {
  TabsListProps,
  TabsOrientation,
  TabsPanelProps,
  TabsPanelState,
  TabsRootProps,
  TabsState,
  TabsTabProps,
  TabsTabState,
  TabsValueChangeDetails,
  TabsValueChangeReason,
} from './tabsTypes'

type TabsContextValue = {
  value: string | undefined
  orientation: TabsOrientation
  select: (value: string, reason: TabsValueChangeReason, event?: Event) => void
  // an uncontrolled root with no default takes the first enabled tab
  claim: (value: string) => void
  idOf: (part: 'tab' | 'panel', value: string) => string
  setPartId: (part: 'tab' | 'panel', value: string, id: string | undefined) => void
}

type ListContextValue = {
  element: { current: HTMLElement | null }
  tabs: Map<HTMLElement, { value: string; disabled: boolean }>
  activateOnFocus: boolean
  group: RovingGroup
}

const TabsContext = /* @__PURE__ */ createContext<TabsContextValue | null>(null)
const ListContext = /* @__PURE__ */ createContext<ListContextValue | null>(null)

function useTabs(part: string) {
  const tabs = use(TabsContext)
  if (!tabs) throw new Error(`Tabs.${part} must be inside Tabs.Root`)
  return tabs
}

function useList(part: string) {
  const list = use(ListContext)
  if (!list) throw new Error(`Tabs.${part} must be inside Tabs.List`)
  return list
}

export function Root({
  value: valueProp,
  defaultValue,
  onValueChange,
  orientation = 'horizontal',
  ...props
}: TabsRootProps): ReactElement {
  const [inner, setInner] = useState(defaultValue)
  const value = valueProp ?? inner
  const base = useId()
  const controlled = valueProp !== undefined
  const [customIds, setCustomIds] = useState<ReadonlyMap<string, string>>(() => new Map())
  const setPartId = useCallback(
    (part: 'tab' | 'panel', of: string, id: string | undefined) => {
      const key = `${part}:${of}`
      setCustomIds((current) => {
        if (id === undefined ? !current.has(key) : current.get(key) === id) return current
        const next = new Map(current)
        if (id === undefined) next.delete(key)
        else next.set(key, id)
        return next
      })
    },
    [],
  )
  const context = useMemo<TabsContextValue>(
    () => ({
      value,
      orientation,
      select: (next, reason, event) => {
        if (next === value) return
        const details = changeDetails(reason, event)
        onValueChange?.(next, details)
        if (!details.canceled) setInner(next)
      },
      claim: (next) => {
        if (!controlled) setInner((current) => current ?? next)
      },
      idOf: (part, of) =>
        customIds.get(`${part}:${of}`) ?? `${base}-${part}-${of.replace(/\s/g, '_')}`,
      setPartId,
    }),
    [value, orientation, onValueChange, controlled, base, customIds, setPartId],
  )
  const state = useMemo(() => ({ orientation }), [orientation])
  return (
    <TabsContext value={context}>
      {renderPart('div', state, stateAttributes({ orientation }), props, 'tabs')}
    </TabsContext>
  )
}

export function List({
  activateOnFocus = false,
  loopFocus = true,
  ...props
}: TabsListProps): ReactElement {
  const tabs = useTabs('List')
  const element = useRef<HTMLElement>(null)
  const [registry] = useState(
    () => new Map<HTMLElement, { value: string; disabled: boolean }>(),
  )
  const { orientation } = tabs
  // tabbing back in lands on the active tab
  const group = useRovingGroup({ orientation, loop: loopFocus, remember: false })
  const context = useMemo<ListContextValue>(
    () => ({ element, tabs: registry, activateOnFocus, group }),
    [element, registry, activateOnFocus, group],
  )
  return (
    <ListContext value={context}>
      {renderPart(
        'div',
        { orientation },
        {
          ...stateAttributes({ orientation }),
          ref: element,
          role: 'tablist',
          'aria-orientation': orientation,
          onKeyDown: (event) => {
            const moved = group.onKeyDown(event)
            const entry = moved && registry.get(moved)
            if (entry && activateOnFocus) {
              tabs.select(entry.value, 'keyboard', event.nativeEvent)
            }
          },
          onBlur: group.onBlur,
        },
        props,
        'tabs.list',
      )}
    </ListContext>
  )
}

// the tabs in the list, in order, that focus can move to
function enabledTabs(list: HTMLElement) {
  return Array.from(
    list.querySelectorAll<HTMLElement>('[role="tab"]:not(:disabled)'),
  ).filter((tab) => tab.closest('[role="tablist"]') === list)
}

export function Tab({
  value,
  disabled = false,
  onClose,
  closeLabel,
  ...props
}: TabsTabProps): ReactElement {
  const tabs = useTabs('Tab')
  const list = useList('Tab')
  const { claim, orientation, setPartId } = tabs
  const explicitId = typeof props.id === 'string' ? props.id : undefined
  useLayoutEffect(() => {
    if (!explicitId) return
    setPartId('tab', value, explicitId)
    return () => setPartId('tab', value, undefined)
  }, [setPartId, value, explicitId])
  useLayoutEffect(() => {
    if (!disabled) claim(value)
  }, [claim, value, disabled])
  const active = tabs.value === value
  const roving = useRovingItem(list.group, { focusable: !disabled, preferred: active })
  const { tabs: registry } = list
  // stable, so the roving item keeps its element across renders
  const ref = useMemo(
    () =>
      mergeRefs(roving.ref, (node: HTMLElement | null) => {
        if (!node) return
        registry.set(node, { value, disabled })
        return () => {
          registry.delete(node)
        }
      }),
    [roving.ref, registry, value, disabled],
  )
  const state = useMemo(
    () => ({ active, disabled, orientation }),
    [active, disabled, orientation],
  )
  const tabId = explicitId ?? tabs.idOf('tab', value)
  // focus on a tab that closes moves to the next tab, or the one before
  const focusNeighbor = (closing: HTMLElement) => {
    const container = list.element.current
    if (!container) return
    const order = enabledTabs(container)
    const at = order.indexOf(closing)
    ;(order[at + 1] ?? order[at - 1])?.focus()
  }
  const tab = renderPart(
    'button',
    state,
    {
      ...stateAttributes({ active, disabled, orientation }),
      ref,
      type: 'button',
      role: 'tab',
      id: tabId,
      'aria-selected': active,
      'aria-controls': active ? tabs.idOf('panel', value) : undefined,
      disabled,
      tabIndex: roving.tabIndex,
      onFocus: roving.onFocus,
      onClick: (event) => tabs.select(value, 'tab-press', event.nativeEvent),
      onKeyDown: onClose
        ? (event) => {
            if (event.key !== 'Delete' && event.key !== 'Backspace') return
            event.preventDefault()
            focusNeighbor(event.currentTarget)
            onClose(event.nativeEvent)
          }
        : undefined,
    },
    props,
    'tabs.tab',
  )
  if (!onClose) return tab
  const closeId = `${tabId}-close`
  // a close button can't sit inside the tab's own button, so the two share an item
  return renderPart(
    'div',
    state,
    {
      ...stateAttributes({ active, disabled, orientation, closable: true }),
      role: 'presentation',
      children: (
        <>
          {tab}
          {renderPart(
            'button',
            state,
            {
              ...stateAttributes({ active, disabled, orientation }),
              type: 'button',
              id: closeId,
              tabIndex: -1,
              disabled,
              'aria-label': closeLabel ?? 'Close',
              'aria-labelledby': closeLabel ? undefined : `${closeId} ${tabId}`,
              // keeps focus where it is, unless on the tab it closes
              onMouseDown: (event) => event.preventDefault(),
              onClick: (event) => {
                const closing =
                  event.currentTarget.parentElement?.querySelector('[role="tab"]')
                if (closing instanceof HTMLElement && closing === document.activeElement)
                  focusNeighbor(closing)
                onClose(event.nativeEvent)
              },
              children: (
                <svg width="10" height="10" viewBox="0 0 10 10" aria-hidden>
                  <path d="M1 1l8 8M9 1l-8 8" stroke="currentColor" strokeWidth="1.5" />
                </svg>
              ),
            },
            {},
            'tabs.close',
          )}
        </>
      ),
    },
    {},
    'tabs.item',
  )
}

type Box = {
  left: number
  top: number
  right: number
  bottom: number
  width: number
  height: number
}

// the indicator's position, as Base UI names its variables
type ActiveTabVariables = CSSProperties & Record<`--active-tab-${keyof Box}`, string>

// an element's offset from the page, summed up its offset parents
function pageOffset(element: HTMLElement) {
  let left = 0
  let top = 0
  for (
    let node: Element | null = element;
    node instanceof HTMLElement;
    node = node.offsetParent
  ) {
    left += node.offsetLeft
    top += node.offsetTop
  }
  return { left, top }
}

export function Indicator(props: PartProps<TabsState>): ReactElement | null {
  const tabs = useTabs('Indicator')
  const list = useList('Indicator')
  const [box, setBox] = useState<Box | null>(null)
  const { value, orientation } = tabs
  useLayoutEffect(() => {
    const container = list.element.current
    if (!container) return
    // a closable tab spans its close button too
    const tabBox = (tab: HTMLElement) => {
      const item = tab.parentElement
      return item?.hasAttribute('data-closable') ? item : tab
    }
    const measure = () => {
      const found = [...list.tabs].find(([, entry]) => entry.value === value)?.[0]
      if (!found) {
        setBox(null)
        return
      }
      const tab = tabBox(found)
      const from = pageOffset(container)
      const at = pageOffset(tab)
      const left = at.left - from.left - container.clientLeft
      const top = at.top - from.top - container.clientTop
      const width = tab.offsetWidth
      const height = tab.offsetHeight
      const next: Box = {
        left,
        top,
        right: container.scrollWidth - left - width,
        bottom: container.scrollHeight - top - height,
        width,
        height,
      }
      setBox((prev) =>
        prev &&
        prev.left === next.left &&
        prev.top === next.top &&
        prev.right === next.right &&
        prev.bottom === next.bottom &&
        prev.width === next.width &&
        prev.height === next.height
          ? prev
          : next,
      )
    }
    const observer = new ResizeObserver(measure)
    const observe = () => {
      observer.disconnect()
      observer.observe(container)
      for (const tab of list.tabs.keys()) observer.observe(tabBox(tab))
    }
    measure()
    observe()
    // a tab added or removed before the active one moves it without resizing it
    const mutations = new MutationObserver(observe)
    mutations.observe(container, { childList: true, subtree: true })
    return () => {
      observer.disconnect()
      mutations.disconnect()
    }
  }, [list, value])
  const state = useMemo(() => ({ orientation }), [orientation])
  if (!box) return null
  const style: ActiveTabVariables = {
    '--active-tab-left': `${box.left}px`,
    '--active-tab-top': `${box.top}px`,
    '--active-tab-right': `${box.right}px`,
    '--active-tab-bottom': `${box.bottom}px`,
    '--active-tab-width': `${box.width}px`,
    '--active-tab-height': `${box.height}px`,
  }
  return renderPart(
    'span',
    state,
    {
      ...stateAttributes({ orientation }),
      role: 'presentation',
      style,
    },
    props,
    'tabs.indicator',
  )
}

export function Panel({
  value,
  keepMounted = false,
  ...props
}: TabsPanelProps): ReactElement | null {
  const tabs = useTabs('Panel')
  const hidden = tabs.value !== value
  const { orientation, setPartId } = tabs
  const explicitId = typeof props.id === 'string' ? props.id : undefined
  useLayoutEffect(() => {
    if (hidden && !keepMounted) return
    if (!explicitId) return
    setPartId('panel', value, explicitId)
    return () => setPartId('panel', value, undefined)
  }, [setPartId, value, explicitId, hidden, keepMounted])
  const state = useMemo(() => ({ hidden, orientation }), [hidden, orientation])
  if (hidden && !keepMounted) return null
  return renderPart(
    'div',
    state,
    {
      ...stateAttributes({ hidden, orientation }),
      role: 'tabpanel',
      id: explicitId ?? tabs.idOf('panel', value),
      'aria-labelledby': tabs.idOf('tab', value),
      hidden,
      tabIndex: 0,
    },
    props,
    'tabs.panel',
  )
}
