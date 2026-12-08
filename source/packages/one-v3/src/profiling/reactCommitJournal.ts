import { reactPassCauses } from './reactPassCauses'

type FramePhase = { intervalMs: number; sinceTickMs: number }
type Commit = {
  id: number
  atMs: number
  lane: 'sync' | 'default' | 'transition' | 'unknown'
  causes: string[]
  component: string
  scrolling: boolean
  renderMs: number
  yields: number
  updateAgeMs: number
  mutationMs: number | null
  commitMs: number | null
  mountBatch: number
  mountMs: number | null
  mountedAfterUpdateMs: number | null
  startFrame: FramePhase | null
  endFrame: FramePhase | null
  nextScrollSlackMs: number | null
}

function decode(journal: Record<string, unknown>) {
  const kinds = journal.kinds
  const commits = new Map<number, Commit>()
  if (!Array.isArray(kinds) || !Array.isArray(journal.events)) return commits
  const mounts = new Map<number, { ms: number; at: number }>()
  let pendingFrame: Commit[] = []
  let batch = 0
  let row: Commit | undefined
  let ending = false
  let interval = 0
  let name: number[] = []
  const decoder = new TextDecoder()
  for (const event of journal.events) {
    if (!Array.isArray(event) || event.length !== 3) continue
    const [at, index, value] = event
    if (!Number.isInteger(at) || !Number.isInteger(index) || !Number.isInteger(value))
      continue
    const kind = kinds[index]
    if (kind !== 'reactComponentBytes' && name.length) {
      if (row) row.component = decoder.decode(Uint8Array.from(name))
      name = []
    }
    if (kind === 'reactPass') {
      row = {
        id: value,
        atMs: at,
        lane: 'unknown',
        causes: [],
        component: '',
        scrolling: false,
        renderMs: 0,
        yields: 0,
        updateAgeMs: 0,
        mutationMs: null,
        commitMs: null,
        mountBatch: 0,
        mountMs: null,
        mountedAfterUpdateMs: null,
        startFrame: null,
        endFrame: null,
        nextScrollSlackMs: null,
      }
      commits.set(value, row)
      ending = false
      interval = 0
    } else if (kind === 'reactPassEnd' || kind === 'reactMutationEnd') {
      row = commits.get(value)
      ending = true
      interval = 0
    } else if (kind === 'mountBatch') batch = value
    else if (kind === 'mountUs') {
      if (batch) mounts.set(batch, { ms: value / 1000, at })
      batch = 0
    } else if (kind === 'nativeScrollPhase') {
      pendingFrame = []
    } else if (kind === 'scrollCommitSlackUs') {
      for (const commit of pendingFrame)
        commit.nextScrollSlackMs = (value - 0x800000) / 1000
      pendingFrame = []
    } else if (row) {
      switch (kind) {
        case 'reactPassFlags': {
          const lane = value & 3
          row.lane =
            lane === 1
              ? 'sync'
              : lane === 2
                ? 'transition'
                : lane === 3
                  ? 'default'
                  : 'unknown'
          row.scrolling = Boolean(value & (1 << 16))
          if (row.scrolling) pendingFrame.push(row)
          row.causes = reactPassCauses(value >>> 2)
          break
        }
        case 'reactRenderUs':
          row.renderMs = value / 1000
          break
        case 'reactRenderYields':
          row.yields = value
          break
        case 'reactUpdateAgeUs':
          row.updateAgeMs = value / 1000
          break
        case 'reactMutationUs':
          row.mutationMs = value / 1000
          break
        case 'reactPassUs':
          row.commitMs = value / 1000
          break
        case 'reactMountBatch':
          row.mountBatch = value
          break
        case 'reactFrameIntervalUs':
          interval = value / 1000
          break
        case 'reactFramePhaseUs':
          if (interval)
            row[ending ? 'endFrame' : 'startFrame'] = {
              intervalMs: interval,
              sinceTickMs: value / 1000,
            }
          break
        case 'reactComponentBytes':
          for (let shift = 0; shift < 24; shift += 8) {
            const byte = (value >>> shift) & 255
            if (byte) name.push(byte)
          }
          break
      }
    }
  }
  for (const row of commits.values()) {
    const mount = mounts.get(row.mountBatch)
    if (mount) {
      row.mountMs = mount.ms
      row.mountedAfterUpdateMs = row.updateAgeMs + mount.at - row.atMs
    } else if (!row.mountBatch && row.mutationMs !== null) row.mountMs = 0
  }
  return commits
}

export function summarizeCommitJournals(
  journals: Record<string, unknown>[],
  cutoff: number,
) {
  const sessions = new Map<
    string,
    { launchTimeMs: number; build: unknown; rows: Map<number, Commit> }
  >()
  for (const journal of journals) {
    const launch = journal.launchTimeMs
    if (
      typeof launch !== 'number' ||
      !Array.isArray(journal.kinds) ||
      !journal.kinds.includes('reactPass')
    )
      continue
    const key = JSON.stringify([launch, journal.executableUUID, journal.build])
    const session = sessions.get(key) ?? {
      launchTimeMs: launch,
      build: journal.build,
      rows: new Map<number, Commit>(),
    }
    sessions.set(key, session)
    for (const row of decode(journal).values()) {
      if (row.commitMs === null || row.lane === 'unknown' || launch + row.atMs < cutoff)
        continue
      const previous = session.rows.get(row.id)
      row.nextScrollSlackMs ??= previous?.nextScrollSlackMs ?? null
      row.mountMs ??= previous?.mountMs ?? null
      row.mountedAfterUpdateMs ??= previous?.mountedAfterUpdateMs ?? null
      session.rows.set(row.id, row)
    }
  }
  return [...sessions.values()].map(({ launchTimeMs, build, rows }) => {
    const commits = [...rows.values()].sort((a, b) => a.atMs - b.atMs || a.id - b.id)
    const sync = commits.filter((row) => row.lane === 'sync')
    const time = (rows: Commit[]) =>
      rows.reduce((ms, row) => ms + row.renderMs + (row.commitMs ?? 0), 0)
    const totalMs = time(commits)
    const measured = commits.flatMap((row) => (row.startFrame ? [row.startFrame] : []))
    const observed = commits.filter((row) => row.nextScrollSlackMs !== null)
    const mountDelays = commits
      .flatMap((row) =>
        row.mountedAfterUpdateMs === null ? [] : [row.mountedAfterUpdateMs],
      )
      .sort((a, b) => a - b)
    return {
      observedScrollDeadlines: observed.length,
      commitsBeforeLateScrollDeadline: observed.filter(
        (row) => row.nextScrollSlackMs! < 0,
      ).length,
      updateToMountP95Ms: mountDelays[Math.ceil(mountDelays.length * 0.95) - 1] ?? null,
      launchTimeMs,
      build,
      count: commits.length,
      syncCount: sync.length,
      syncCommitPct: commits.length ? (100 * sync.length) / commits.length : null,
      syncTimePct: totalMs ? (100 * time(sync)) / totalMs : null,
      storeSyncCount: sync.filter((row) => row.causes.includes('useSyncExternalStore'))
        .length,
      measuredStarts: measured.length,
      lastQuarterStarts: measured.filter(
        (phase) =>
          phase.sinceTickMs >= phase.intervalMs * 0.75 &&
          phase.sinceTickMs < phase.intervalMs,
      ).length,
      pastDeadlineStarts: measured.filter(
        (phase) => phase.sinceTickMs >= phase.intervalMs,
      ).length,
      commits,
    }
  })
}
