export type RowPoolEntry = {
  rawType: string
  pinned: boolean
  slot: string
  order: number
}

export type PlannedRow = {
  order: number
  slot: string
  key: string
  index: number
}

export type RowPool = {
  plan(
    indices: readonly number[],
    getKey: (index: number) => string | undefined,
    getType: (index: number) => string,
    isPinned: (index: number) => boolean,
  ): { rows: PlannedRow[]; next: Map<string, RowPoolEntry> }
  commit(next: Map<string, RowPoolEntry> | undefined): void
}

// Reuses mounted row slots across items of the same type while keeping a
// stable sibling order so upward scrolling does not reorder existing rows.
export function createRowPool(): RowPool {
  let committed = new Map<string, RowPoolEntry>()
  let nextId = 0
  return {
    plan(indices, getKey, getType, isPinned) {
      const active = new Map<string, { rawType: string; pinned: boolean }>()
      for (let i = 0; i < indices.length; i++) {
        const index = indices[i]!
        const key = getKey(index)
        if (key !== undefined)
          active.set(key, { rawType: getType(index), pinned: isPinned(index) })
      }
      const free = new Map<string, Array<{ slot: string; order: number }>>()
      for (const [key, entry] of committed) {
        const current = active.get(key)
        if (!current || current.rawType !== entry.rawType) {
          const bucket = `${entry.pinned ? 'p' : 'u'}:${entry.rawType}`
          let list = free.get(bucket)
          if (!list) {
            list = []
            free.set(bucket, list)
          }
          list.push({ slot: entry.slot, order: entry.order })
        }
      }
      const next = new Map<string, RowPoolEntry>()
      const rows: PlannedRow[] = []
      for (let i = 0; i < indices.length; i++) {
        const index = indices[i]!
        const key = getKey(index)
        if (key === undefined) continue
        const { rawType, pinned } = active.get(key)!
        const existing = committed.get(key)
        let slot: string
        let order: number
        if (existing && existing.rawType === rawType) {
          slot = existing.slot
          order = existing.order
        } else {
          const list = free.get(`${pinned ? 'p' : 'u'}:${rawType}`)
          if (list && list.length > 0) {
            const reused = list.pop()!
            slot = reused.slot
            order = reused.order
          } else {
            order = nextId++
            slot = `~${order}`
          }
        }
        next.set(key, { rawType, pinned, slot, order })
        rows.push({ order, slot, key, index })
      }
      rows.sort((a, b) => a.order - b.order)
      return { rows, next }
    },
    commit(next) {
      committed = next ?? new Map()
    },
  }
}
