import {
  createContext,
  use,
  useCallback,
  useLayoutEffect,
  useMemo,
  useRef,
  type ReactElement,
} from 'react'
import type { ListItemProps, ListRootProps } from './listTypes'

export type { ListItemProps, ListRootProps } from './listTypes'

type ListContextValue = {
  onSelect?: (value: string) => void
  selectedValue?: string | null
}

const ListContext = createContext<ListContextValue | null>(null)

export function Root({
  children,
  onSelect,
  selectedValue,
  style,
  contentInset,
  scrollEnabled = true,
  'data-testid': testID,
  ...target
}: ListRootProps): ReactElement {
  // items re-render on every context change, so the value follows only what
  // they read as data: whether selection exists, through one stable callback
  // that calls the latest handler, and the selected value itself. a fresh
  // inline handler from the parent then costs no row a render.
  const onSelectRef = useRef(onSelect)
  useLayoutEffect(() => {
    onSelectRef.current = onSelect
  })
  const select = useCallback((value: string) => onSelectRef.current?.(value), [])
  const hasOnSelect = Boolean(onSelect)
  const ctx = useMemo(
    () => ({ onSelect: hasOnSelect ? select : undefined, selectedValue }),
    [hasOnSelect, select, selectedValue],
  )
  const resolvedStyle = useMemo(
    () => ({
      listStyle: 'none',
      margin: 0,
      paddingTop: contentInset?.top ?? 0,
      paddingRight: contentInset?.right ?? 0,
      paddingBottom: contentInset?.bottom ?? 0,
      paddingLeft: contentInset?.left ?? 0,
      overflowY: scrollEnabled ? ('auto' as const) : ('visible' as const),
      ...style,
    }),
    [
      contentInset?.bottom,
      contentInset?.left,
      contentInset?.right,
      contentInset?.top,
      scrollEnabled,
      style,
    ],
  )
  return (
    <ListContext value={ctx}>
      <ul data-testid={testID} {...target} style={resolvedStyle}>
        {children}
      </ul>
    </ListContext>
  )
}

export function Item({
  value,
  onSelect,
  disabled = false,
  children,
  style,
  'data-testid': testID,
  ...target
}: ListItemProps): ReactElement {
  const list = use(ListContext)
  const listOnSelect = list?.onSelect
  const selectable = Boolean(onSelect || (value !== undefined && listOnSelect))
  const interactive = !disabled && selectable
  const selected =
    value !== undefined && list?.selectedValue != null && list.selectedValue === value
  // keyed on the select callback, not the context value, so a selection
  // change elsewhere in the list leaves this row's handler (and with it the
  // row's props) untouched
  const handleClick = useCallback(() => {
    onSelect?.()
    if (value !== undefined) listOnSelect?.(value)
  }, [listOnSelect, onSelect, value])
  return (
    <li
      data-testid={testID}
      {...target}
      data-disabled={disabled ? '' : undefined}
      data-selected={selected ? '' : undefined}
      aria-disabled={disabled || undefined}
      aria-selected={selectable ? selected : undefined}
      onClick={interactive ? handleClick : undefined}
      style={style}
    >
      {children}
    </li>
  )
}
