import type { PeachInstance } from '../../web/react-client'

const sections = new Set(['thead', 'tbody', 'tfoot'])
const collections = new WeakMap<
  PeachInstance,
  Map<TableCollectionKind, TableCollection>
>()
type TableCollectionKind = 'rows' | 'cells' | 'tBodies'

function tableMembers(
  element: PeachInstance,
  kind: TableCollectionKind,
): PeachInstance[] {
  const tag = element.dom?.tag
  const { mounted: children } = element
  if (kind === 'cells')
    return tag === 'tr'
      ? children.filter((cell) => cell.dom?.tag === 'td' || cell.dom?.tag === 'th')
      : []
  if (kind === 'tBodies')
    return tag === 'table' ? children.filter((child) => child.dom?.tag === 'tbody') : []
  if (sections.has(tag ?? '')) return children.filter((row) => row.dom?.tag === 'tr')
  if (tag !== 'table') return []
  const head: PeachInstance[] = []
  const body: PeachInstance[] = []
  const foot: PeachInstance[] = []
  for (const child of children) {
    if (child.dom?.tag === 'tr') body.push(child)
    else if (child.dom?.tag === 'thead') head.push(...tableMembers(child, 'rows'))
    else if (child.dom?.tag === 'tbody') body.push(...tableMembers(child, 'rows'))
    else if (child.dom?.tag === 'tfoot') foot.push(...tableMembers(child, 'rows'))
  }
  return [...head, ...body, ...foot]
}

export class TableCollection {
  readonly [index: number]: PeachInstance
  constructor(private readonly read: () => PeachInstance[]) {
    return new Proxy(this, {
      get(target, key, receiver) {
        if (typeof key !== 'string' || key in target)
          return Reflect.get(target, key, receiver)
        if (/^(0|[1-9]\d*)$/.test(key)) return target.item(Number(key)) ?? undefined
        return target.namedItem(key) ?? undefined
      },
    })
  }

  get length() {
    return this.read().length
  }

  item(index: number) {
    return this.read()[index >>> 0] ?? null
  }

  namedItem(name: string) {
    const id = String(name)
    if (!id) return null
    return this.read().find((node) => node.id === id || node.name === id) ?? null
  }

  [Symbol.iterator]() {
    return this.read()[Symbol.iterator]()
  }
}

export function tableCollection(
  element: PeachInstance,
  kind: TableCollectionKind,
): TableCollection {
  let groups = collections.get(element)
  if (!groups) collections.set(element, (groups = new Map()))
  let collection = groups.get(kind)
  if (!collection)
    groups.set(
      kind,
      (collection = new TableCollection(() => tableMembers(element, kind))),
    )
  return collection
}

export function tableIndex(
  node: PeachInstance,
  kind: TableCollectionKind,
  table = false,
): number {
  const parent = node.parentNode
  if (!parent || !('dom' in parent)) return -1
  const candidate: PeachInstance['parentNode'] =
    table && sections.has(parent.dom?.tag ?? '') ? parent.parentNode : parent
  if (!candidate || !('dom' in candidate)) return -1
  if (table && candidate.dom?.tag !== 'table') return -1
  return tableMembers(candidate, kind).indexOf(node)
}

export function tableSpan(element: PeachInstance, attribute: 'colspan' | 'rowspan') {
  const value = element.getAttribute(attribute)?.match(/^\s*\+?(\d+)/)?.[1]
  return value === undefined ? 1 : tableSpanValue(Number(value), attribute)
}

export function tableSpanValue(value: number, attribute: 'colspan' | 'rowspan') {
  const natural = value >>> 0
  return attribute === 'rowspan'
    ? Math.min(natural, 65534)
    : Math.min(Math.max(natural, 1), 1000)
}
