import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import { useControlled } from '../controlled'
import { tableSortDirections, type TableProps, type TableSort } from '../listTypes'
import NativeTableCell from '../specs/OneNativeTableCellNativeComponent.native'
import NativeTable from '../specs/OneNativeTableNativeComponent.native'

export function Table<Item extends object>({
  data,
  idKey,
  columns,
  sort,
  onSortChange,
  revision = 0,
  children,
  style,
  swiftStyle,
  ...props
}: TableProps<Item>) {
  if (typeof children !== 'function')
    throw new Error(
      'iOS.Table takes a render function of its item and column; pass (item, column) => content',
    )
  if (!Array.isArray(data)) throw new Error('iOS.Table data must be an array of items')
  if (!Array.isArray(columns) || columns.length === 0)
    throw new Error('iOS.Table columns must be a non-empty array of { id, title }')
  const columnIds = new Set<string>()
  for (const column of columns) {
    if (typeof column.id !== 'string' || !column.id)
      throw new Error('iOS.Table column ids must be non-empty strings')
    if (typeof column.title !== 'string' || !column.title)
      throw new Error(`iOS.Table column ${column.id} needs a non-empty title`)
    if (columnIds.has(column.id))
      throw new Error(`iOS.Table column id ${column.id} appears twice`)
    columnIds.add(column.id)
  }
  const sortable = onSortChange !== undefined
  if (sortable && sort === undefined)
    throw new Error(
      'iOS.Table onSortChange needs sort, the sorted column or null for none',
    )
  if (!sortable && sort !== undefined)
    throw new Error('iOS.Table sort needs onSortChange, which makes the headers sort')
  if (sort) {
    if (!columnIds.has(sort.column))
      throw new Error(`iOS.Table sort column ${sort.column} is not one of its columns`)
    if (!tableSortDirections.includes(sort.direction))
      throw new Error(
        `iOS.Table sort direction must be one of ${tableSortDirections.join(', ')}`,
      )
  }
  const controlled = useControlled<{
    sort: string
    eventCount: number
    revision: number
  }>((event) => {
    const next: unknown = JSON.parse(event.sort)
    if (
      next === null ||
      typeof next !== 'object' ||
      !('column' in next) ||
      typeof next.column !== 'string' ||
      !('ascending' in next) ||
      typeof next.ascending !== 'boolean'
    )
      throw new Error('iOS.Table emitted an invalid sort')
    const change: TableSort = {
      column: next.column,
      direction: next.ascending ? 'ascending' : 'descending',
    }
    onSortChange?.(change)
  }, revision)
  const ids = new Set<string>()
  const key = idKey ?? 'id'
  const rows = data.map((item) => {
    const raw: unknown = Reflect.get(item, key)
    if (typeof raw !== 'string' && typeof raw !== 'number')
      throw new Error(
        `iOS.Table item ids must be strings or numbers; ${String(key)} is ${typeof raw}`,
      )
    const id = String(raw)
    if (ids.has(id)) throw new Error(`iOS.Table item id ${id} appears twice`)
    ids.add(id)
    return { id, item }
  })
  return (
    <NativeTable
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={[{ alignSelf: 'stretch' }, style]}
      rows={JSON.stringify(rows.map(({ id }) => ({ id })))}
      columns={JSON.stringify(columns.map(({ id, title }) => ({ id, title })))}
      sortable={sortable}
      sort={
        sort
          ? JSON.stringify({
              column: sort.column,
              ascending: sort.direction === 'ascending',
            })
          : ''
      }
      acknowledgedEvent={controlled.acknowledgedEvent}
      revision={revision}
      onNativeTableSortChange={({ nativeEvent }) =>
        controlled.onNativeChange(nativeEvent)
      }
    >
      {rows.flatMap(({ id, item }) =>
        columns.map((column) => {
          const content = children(item, column)
          assertOneNativeChildren(content, 'iOS.Table')
          return (
            <NativeTableCell
              key={`${id}\u0000${column.id}`}
              rowId={id}
              columnId={column.id}
            >
              <InsideContainer value={true}>{content}</InsideContainer>
            </NativeTableCell>
          )
        }),
      )}
    </NativeTable>
  )
}
