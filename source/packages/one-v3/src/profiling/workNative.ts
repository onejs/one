import { readFileSync } from 'node:fs'

type Row = Record<string, unknown>
type Filter = { kinds: string[]; route?: string; target?: string }
type State = 'idle' | 'scroll' | 'animation'
type Driver = {
  driver: string
  node?: number
  property?: string
  count: number
  totalMs: number
}
type Operation = { kind: string; count: number; totalMs: number; drivers: Driver[] }
type Window = {
  renderCounts?: Row
  kind: State
  route: string
  target?: string
  startWallMs: number
  durationMs: number
  operations: Operation[]
}
type Finding = {
  renders: { component: string; count: number }[]
  build: string
  route: string
  target?: string
  state: State
  operation: string
  seconds: number
  count: number
  totalMs: number
  peakPerSecond: number
  longestFlaggedSeconds: number
  drivers: Driver[]
}

const record = (value: unknown): value is Row =>
  !!value && typeof value === 'object' && !Array.isArray(value)
const number = (value: unknown): value is number =>
  typeof value === 'number' && Number.isFinite(value) && value >= 0
const ops = ['mount', 'commit', 'layout', 'tick', 'shader']
const names: Record<string, string> = {
  mount: 'mounts',
  commit: 'commits',
  layout: 'layouts',
  tick: 'display-link ticks',
  shader: 'uniform writes',
}

export function* telemetryEvents(file: string) {
  const input = readFileSync(file, 'utf8').trim()
  const entries = /^\{\s*\n/.test(input) ? [input] : input.split('\n')
  for (const [index, line] of entries.entries()) {
    if (!line.trim()) continue
    let value: unknown
    try {
      value = JSON.parse(line)
    } catch {
      throw new Error(`Invalid JSON in ${file} at line ${index + 1}.`)
    }
    if (!record(value)) continue
    if (record(value.device) && Array.isArray(value.events)) {
      for (const event of value.events) if (record(event)) yield event
    } else yield value
  }
}

function readWindow(value: unknown): Window | undefined {
  if (
    !record(value) ||
    (value.kind !== 'idle' && value.kind !== 'animation' && value.kind !== 'scroll') ||
    !number(value.startWallMs) ||
    !number(value.durationMs) ||
    !value.durationMs ||
    !Array.isArray(value.operations)
  )
    return
  const operations: Operation[] = []
  for (const op of value.operations) {
    if (
      !record(op) ||
      typeof op.kind !== 'string' ||
      !ops.includes(op.kind) ||
      !number(op.count) ||
      !number(op.totalMs)
    )
      return
    const drivers: Driver[] = []
    for (const d of Array.isArray(op.drivers) ? op.drivers : []) {
      if (
        record(d) &&
        typeof d.driver === 'string' &&
        number(d.count) &&
        number(d.totalMs)
      )
        drivers.push({
          driver: d.driver,
          node: number(d.node) ? d.node : undefined,
          property: typeof d.property === 'string' ? d.property : undefined,
          count: d.count,
          totalMs: d.totalMs,
        })
    }
    operations.push({ kind: op.kind, count: op.count, totalMs: op.totalMs, drivers })
  }
  return {
    renderCounts: record(value.renderCounts) ? value.renderCounts : undefined,
    kind: value.kind,
    target: typeof value.target === 'string' ? value.target : undefined,
    route: typeof value.route === 'string' ? value.route : 'unknown',
    startWallMs: value.startWallMs,
    durationMs: value.durationMs,
    operations,
  }
}

function summarize(snapshots: Row[], filter: Filter, legacy: boolean) {
  const groups = new Map<string, { build: string; rows: Map<number, Window> }>()
  const seenBuilds = new Set<string>()
  for (const snapshot of snapshots) {
    const build = typeof snapshot.build === 'string' ? snapshot.build : ''
    const id = snapshot.executableUUID || build
    const raw = legacy ? quietJournalWindows(snapshot) : snapshot.workWindows
    if (!Array.isArray(raw)) continue
    if (build) seenBuilds.add(build)
    for (const value of raw) {
      const row = readWindow(value)
      if (
        !row ||
        (filter.kinds.length && !filter.kinds.includes(row.kind)) ||
        (filter.route && !row.route.includes(filter.route)) ||
        (filter.target && !row.target?.includes(filter.target))
      )
        continue
      const key = JSON.stringify([id, row.route, row.kind, row.target])
      const group = groups.get(key) ?? { build, rows: new Map<number, Window>() }
      if (row.renderCounts || !group.rows.has(row.startWallMs))
        group.rows.set(row.startWallMs, row)
      groups.set(key, group)
    }
  }
  const findings: Finding[] = []
  let windows = 0
  let coveredSeconds = 0
  for (const { build, rows } of groups.values()) {
    seenBuilds.delete(build)
    const ordered = [...rows.values()].sort((a, b) => a.startWallMs - b.startWallMs)
    const first = ordered[0]!
    const seconds = ordered.reduce((sum, row) => sum + row.durationMs / 1000, 0)
    coveredSeconds += seconds
    windows += ordered.length
    for (const kind of legacy ? ['mount', 'commit'] : ops) {
      const finding: Finding = {
        build,
        route: first.route,
        target: first.target,
        state: first.kind,
        operation: kind,
        seconds,
        count: 0,
        totalMs: 0,
        peakPerSecond: 0,
        longestFlaggedSeconds: 0,
        drivers: [],
        renders: [],
      }
      const sources = new Map<string, Driver>()
      const renders = new Map<string, number>()
      let until = -1
      let consecutive = 0
      for (const row of ordered) {
        const op = row.operations.find((item) => item.kind === kind)
        if (!op) continue
        finding.count += op.count
        finding.totalMs += op.totalMs
        if (kind === 'commit' && row.renderCounts) {
          for (const [name, count] of Object.entries(row.renderCounts))
            if (number(count)) renders.set(name, (renders.get(name) ?? 0) + count)
        }
        for (const observed of op.drivers) {
          const shader =
            kind === 'mount' && observed.node
              ? row.operations
                  .find((item) => item.kind === 'shader')
                  ?.drivers.find((source) => source.node === observed.node)
              : undefined
          const driver = shader
            ? { ...observed, driver: observed.driver + ' · ' + shader.driver }
            : observed
          const key = JSON.stringify([driver.driver, driver.node, driver.property])
          const sum = sources.get(key)
          if (sum) {
            sum.count += driver.count
            sum.totalMs += driver.totalMs
          } else sources.set(key, { ...driver })
        }
        const elapsed = row.durationMs / 1000
        const rate = op.count / elapsed
        if (elapsed >= 0.999999)
          finding.peakPerSecond = Math.max(finding.peakPerSecond, rate)
        const flagged =
          row.kind === 'scroll'
            ? kind === 'commit' && op.count > 0
            : elapsed >= 0.999999 &&
              (row.kind === 'idle' || !['tick', 'shader'].includes(kind)) &&
              (rate > 2 || op.totalMs / elapsed > 5)
        if (flagged) {
          consecutive =
            (Math.abs(row.startWallMs - until) < 0.01 ? consecutive : 0) + elapsed
          until = row.startWallMs + row.durationMs
          finding.longestFlaggedSeconds = Math.max(
            finding.longestFlaggedSeconds,
            consecutive,
          )
        }
      }
      finding.renders = [...renders.entries()]
        .sort((a, b) => b[1] - a[1])
        .slice(0, 2)
        .map(([component, count]) => ({ component, count }))
      finding.drivers = [...sources.values()]
        .sort((a, b) => b.totalMs - a.totalMs || b.count - a.count)
        .slice(0, 2)
      if (finding.count || (legacy && kind === 'mount')) findings.push(finding)
    }
  }
  findings.sort(
    (a, b) =>
      Number(!!b.longestFlaggedSeconds) - Number(!!a.longestFlaggedSeconds) ||
      b.totalMs / b.seconds - a.totalMs / a.seconds ||
      b.count / b.seconds - a.count / a.seconds,
  )
  return { windows, coveredSeconds, rows: findings, uncoveredBuilds: [...seenBuilds] }
}

export function summarizeWork(snapshots: Row[], filter: Filter = { kinds: [] }) {
  return summarize(snapshots, filter, false)
}

// A full second bracketed by the foreground heartbeat is observable even when it has zero mounts.
// A one-second guard on both sides excludes gesture delivery, scrolling, and navigation tails.
function quietJournalWindows(snapshot: Row): Window[] | undefined {
  if (
    Array.isArray(snapshot.workWindows) ||
    !Array.isArray(snapshot.events) ||
    !Array.isArray(snapshot.kinds) ||
    !Array.isArray(snapshot.routes) ||
    !number(snapshot.windowStartMs) ||
    !number(snapshot.windowEndMs) ||
    !number(snapshot.launchTimeMs) ||
    snapshot.bufferWrappedDuringSnapshot === true ||
    snapshot.windowEndMs - snapshot.windowStartMs > 60001 ||
    !snapshot.kinds.includes('mountUs') ||
    !snapshot.kinds.includes('memoryMiB')
  )
    return
  const start = Math.ceil(snapshot.windowStartMs / 1000)
  const end = Math.floor(snapshot.windowEndMs / 1000)
  if (end <= start) return []
  const buckets = Array.from({ length: end - start }, () => ({
    blocked: false,
    mounts: 0,
    commits: 0,
    mountUs: 0,
    commitUs: 0,
  }))
  function exclude(from: number, to: number) {
    for (
      let i = Math.max(start, Math.floor(from / 1000) - 1);
      i < Math.min(end, Math.ceil(to / 1000) + 1);
      ++i
    )
      buckets[i - start]!.blocked = true
  }
  exclude(snapshot.windowStartMs, snapshot.windowStartMs)
  exclude(snapshot.windowEndMs, snapshot.windowEndMs)
  const active = new Map<string, number>()
  const routes: [number, string][] = []
  const beats: number[] = []
  const kinds = snapshot.kinds,
    routeNames = snapshot.routes
  const setRoute = (at: number, id: unknown) => {
    const route = number(id) ? routeNames[id - 1] : undefined
    routes.push([at, typeof route === 'string' ? route : ''])
  }
  setRoute(snapshot.windowStartMs, snapshot.initialRoute)
  for (const event of snapshot.events) {
    if (
      !Array.isArray(event) ||
      !number(event[0]) ||
      !number(event[1]) ||
      !number(event[2])
    )
      continue
    const [at, id, v] = event
    const name = kinds[id]
    const b = buckets[Math.floor(at / 1000) - start]
    if (name === 'mountUs' && b) {
      ++b.mounts
      b.mountUs += v
    }
    if (name === 'reactCommitUs' && b) {
      ++b.commits
      b.commitUs += v
    }
    if (name === 'memoryMiB') beats.push(at)
    if (name === 'route') setRoute(at, v)
    let phase = ''
    let begin = false
    if (name === 'lifecycle') {
      phase = 'inactive'
      begin = v !== 1
    } else if (name === 'touchPhase') {
      phase = 'touch'
      begin = v === 1 || v === 2
    } else if (name === 'nativeScrollPhase' && v >= 1 && v <= 4) {
      phase = v <= 2 ? 'drag' : 'momentum'
      begin = v % 2 === 1
    } else if (typeof name === 'string' && /^transition(In|Out)(End)?$/.test(name)) {
      phase = name.replace(/End$/, '')
      begin = !name.endsWith('End')
    }
    if (phase) {
      if (begin) {
        if (!active.has(phase)) active.set(phase, at)
      } else {
        exclude(
          active.get(phase) ?? (phase === 'inactive' ? at : snapshot.windowStartMs),
          at,
        )
        active.delete(phase)
      }
    }
    if (
      phase ||
      [
        'input',
        'touchDeliveryUs',
        'nativeScrollPhase',
        'scrollStep',
        'scrollCommitSlackUs',
        'route',
        'keyboard',
        'rotation',
      ].includes(name)
    )
      exclude(at, at)
  }
  for (const since of active.values()) exclude(since, snapshot.windowEndMs)
  const rows: Window[] = []
  let beat = 0,
    route = 0
  for (let i = 0; i < buckets.length; ++i) {
    const at = (start + i) * 1000,
      b = buckets[i]!
    while (beat + 1 < beats.length && beats[beat + 1]! <= at) ++beat
    while (route + 1 < routes.length && routes[route + 1]![0] <= at) ++route
    const before = beats[beat],
      after = beats[beat + 1]
    if (
      b.blocked ||
      before === undefined ||
      after === undefined ||
      before > at ||
      after - before > 7000 ||
      !routes[route]![1]
    )
      continue
    // an interior heartbeat also proves the rest of this second when its successor is nearby
    if (
      after < at + 1000 &&
      (beats[beat + 2] === undefined || beats[beat + 2]! - after > 7000)
    )
      continue
    rows.push({
      kind: 'idle',
      route: routes[route]![1],
      startWallMs: snapshot.launchTimeMs + at,
      durationMs: 1000,
      operations: [
        { kind: 'mount', count: b.mounts, totalMs: b.mountUs / 1000, drivers: [] },
        { kind: 'commit', count: b.commits, totalMs: b.commitUs / 1000, drivers: [] },
      ],
    })
  }
  return rows
}

export function summarizeJournalWork(snapshots: Row[], filter: Filter = { kinds: [] }) {
  return summarize(snapshots, filter, true)
}

function lines(work: ReturnType<typeof summarizeWork>, legacy: boolean): string[] {
  if (!work.windows)
    return legacy && work.uncoveredBuilds.length
      ? ['Older journal: no covered quiet seconds.']
      : []
  const result = [
    legacy
      ? 'Quiet-screen estimate from older journals (animation and drivers unrecorded)'
      : 'Screen work · inclusive main-thread time, ranked by cost',
  ]
  if (!work.rows.length)
    result.push(`  No work during ${work.coveredSeconds.toFixed(1)} measured seconds.`)
  for (const row of work.rows.slice(0, 6)) {
    const state = legacy ? 'quiet' : row.state
    const peak = row.peakPerSecond > 0 ? `, peak ${row.peakPerSecond.toFixed(0)}/s` : ''
    const alarm = row.longestFlaggedSeconds
      ? ` · ${row.longestFlaggedSeconds.toFixed(1)} s above budget`
      : ''
    result.push(
      `  ${row.route}${row.target ? ' · ' + row.target : ''} · ${state}${row.build ? ' · build ' + row.build : ''} · ${(row.count / row.seconds).toFixed(1)} ${names[row.operation]}/s, ${(row.totalMs / row.seconds).toFixed(1)} ms/s${peak} across ${row.seconds.toFixed(1)} s${alarm}`,
    )
    for (const render of row.renders)
      result.push(`    ${render.component} · ${render.count} renders`)
    for (const d of row.drivers)
      result.push(
        `    ${d.driver}${d.node ? ' · node ' + d.node : ''}${d.property ? ' · ' + d.property : ''} · ${d.count} calls`,
      )
  }
  if (work.rows.some((row) => row.longestFlaggedSeconds))
    result.push(
      '  Idle budget ≤2 calls/s and ≤5 ms/s per operation. Animation checks commits, mounts and layouts. Scroll flags commits.',
    )
  if (legacy && work.uncoveredBuilds.length)
    result.push(`  No covered quiet seconds in build ${work.uncoveredBuilds.join(', ')}.`)
  return result
}

export const formatWork = (work: ReturnType<typeof summarizeWork>) => lines(work, false)
export const formatJournalWork = (work: ReturnType<typeof summarizeJournalWork>) =>
  lines(work, true)
