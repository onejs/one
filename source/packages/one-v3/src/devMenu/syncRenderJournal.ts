import { reactPassCauses } from '../profiling/reactPassCauses'

type Pass = {
  id: number
  component: string
  causes: number
  renderMs: number
  commitMs: number
}

type Snapshot = {
  total: number
  passes: (Omit<Pass, 'causes'> & { causes: string[]; count: number })[]
}

const capacity = 50
let passes: Pass[] | undefined
let counts: Map<string, number> | undefined
let total = 0
let sequence = 0
let snapshot: Snapshot | undefined

export function recordSyncRender(
  component: string,
  causes: number,
  renderMs: number,
  commitMs: number,
) {
  component ||= 'Root'
  const componentCounts = (counts ??= new Map())
  componentCounts.set(component, (componentCounts.get(component) ?? 0) + 1)
  const recent = (passes ??= [])
  recent[total % capacity] = { id: ++sequence, component, causes, renderMs, commitMs }
  total++
  snapshot = undefined
}

export function readSyncRenders(): Snapshot {
  const recent = passes
  return (snapshot ??= {
    total,
    passes: recent
      ? Array.from({ length: recent.length }, (_, index) => {
          const pass = recent[(total - index - 1) % capacity]!
          return {
            ...pass,
            causes: reactPassCauses(pass.causes),
            count: counts?.get(pass.component) ?? 0,
          }
        })
      : [],
  })
}

export function clearSyncRenders() {
  passes = undefined
  counts = undefined
  snapshot = undefined
  total = 0
}
