import {
  Children,
  Fragment,
  isValidElement,
  useCallback,
  useLayoutEffect,
  useMemo,
  useRef,
  type ReactElement,
  type ReactNode,
} from 'react'
import { NativeTableList } from './nativeTableList.ios'
import type { ListItemProps, ListRootProps } from './listTypes'

export type { ListItemProps, ListRootProps } from './listTypes'

type ParsedListEntry = {
  key: string
  value?: string
  selectable: boolean
  onSelect?: () => void
  node: ReactNode
}

export function Item({
  children,
  style,
  'data-testid': testID,
  ...target
}: ListItemProps): ReactElement {
  return (
    <div data-testid={testID} {...target} style={style}>
      {children}
    </div>
  )
}

function isFragmentElement(
  child: ReactElement<unknown>,
): child is ReactElement<{ children?: ReactNode }> {
  return child.type === Fragment
}

function isListItemElement(
  child: ReactElement<unknown>,
): child is ReactElement<ListItemProps> {
  return child.type === Item
}

// whether any collected row is selectable, learned on the same pass so the
// root never walks the entries again to find out
function collectEntries(
  children: ReactNode,
  hasRootOnSelect: boolean,
  out: ParsedListEntry[],
): boolean {
  let anySelectable = false
  for (const child of Children.toArray(children)) {
    if (!isValidElement(child)) continue
    if (isFragmentElement(child)) {
      if (collectEntries(child.props.children, hasRootOnSelect, out)) anySelectable = true
      continue
    }
    if (isListItemElement(child)) {
      const props = child.props
      const index = out.length
      const key =
        props.value ??
        (typeof child.key === 'string' && child.key.length > 0
          ? child.key
          : `item:${index}`)
      const selectable =
        !props.disabled &&
        Boolean(props.onSelect || (props.value !== undefined && hasRootOnSelect))
      if (selectable) anySelectable = true
      out.push({
        key,
        value: props.value,
        selectable,
        onSelect: props.onSelect,
        node: child,
      })
      continue
    }
    const index = out.length
    const key =
      typeof child.key === 'string' && child.key.length > 0 ? child.key : `row:${index}`
    out.push({
      key,
      selectable: false,
      node: child,
    })
  }
  return anySelectable
}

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
  // the table keys its row work off these identities, so they follow only
  // what rows are made of: the children, and whether a root handler exists.
  // the handler itself is read latest through one stable callback, so a
  // fresh inline handler from the parent re-collects and re-binds nothing.
  const onSelectRef = useRef(onSelect)
  useLayoutEffect(() => {
    onSelectRef.current = onSelect
  })
  const hasRootOnSelect = Boolean(onSelect)
  const { entries, anySelectable } = useMemo(() => {
    const collected: ParsedListEntry[] = []
    const selectable = collectEntries(children, hasRootOnSelect, collected)
    return { entries: collected, anySelectable: selectable }
  }, [children, hasRootOnSelect])

  const itemKey = useCallback((entry: ParsedListEntry) => entry.key, [])
  const renderItem = useCallback((entry: ParsedListEntry) => entry.node, [])
  const isItemSelectable = useCallback((entry: ParsedListEntry) => entry.selectable, [])
  const handleSelectItem = useCallback((entry: ParsedListEntry) => {
    entry.onSelect?.()
    if (entry.value !== undefined) onSelectRef.current?.(entry.value)
  }, [])

  return (
    <NativeTableList
      data-testid={testID}
      {...target}
      items={entries}
      itemKey={itemKey}
      renderItem={renderItem}
      estimatedRowHeight={52}
      windowed={false}
      scrollEnabled={scrollEnabled}
      style={style}
      contentInset={contentInset}
      isItemSelectable={isItemSelectable}
      onSelectItem={anySelectable ? handleSelectItem : undefined}
      selectedKey={selectedValue}
    />
  )
}
