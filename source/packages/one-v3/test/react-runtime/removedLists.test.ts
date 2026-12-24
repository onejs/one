import { afterAll, beforeEach, expect, test } from 'bun:test'
import { createElement } from 'react'
import { CommitOp } from '../../../one-runtime/src/web/commit'
import { COMMIT_WORDS, type PeachCore } from '../../../one-runtime/src/web/coreContract'
import { createRoot } from '../../../one-runtime/src/web/react-client'

type Turn = (timedOut: boolean) => Turn | void

const before = {
  platform: process.env.ONE_PLATFORM,
  runtime: process.env.ONE_REACT_RUNTIME,
  scheduler: globalThis.nativeRuntimeScheduler,
}
const turns: Turn[] = []

process.env.ONE_REACT_RUNTIME = 'one'
// work left for later runs as a test asks for it
globalThis.nativeRuntimeScheduler = {
  unstable_NormalPriority: 3,
  unstable_scheduleCallback: (_priority: number, turn: Turn) => ({
    at: turns.push(turn),
  }),
  unstable_cancelCallback() {},
  unstable_shouldYield: () => true,
}

beforeEach(() => {
  turns.length = 0
})

afterAll(() => {
  process.env.ONE_PLATFORM = before.platform
  process.env.ONE_REACT_RUNTIME = before.runtime
  globalThis.nativeRuntimeScheduler = before.scheduler
})

function runTurns() {
  for (let turn = turns.shift(); turn; turn = turns.shift()) {
    const rest = turn(false)
    if (rest) turns.push(rest)
  }
}

// a core that hands out nodes and keeps which of them each commit takes away and releases
function createCore() {
  const commits: { readonly removed: number[]; readonly released: number[] }[] = []
  let nodes = 0
  const core = {
    commits,
    extension: (name: string) => Number(name === 'css-cascade-v1'),
    applyCommit(
      _surface: number,
      words: Uint32Array,
      _payload: Uint8Array,
      results: number,
    ) {
      const commit = { removed: [] as number[], released: [] as number[] }
      const reply = new Uint32Array(results)
      for (let at = 0; at < words.length; at += COMMIT_WORDS) {
        if (words[at] === CommitOp.create) reply[3 + 2 * reply[0]++] = ++nodes
        else if (words[at] === CommitOp.remove) commit.removed.push(words[at + 1])
        else if (words[at] === CommitOp.release) commit.released.push(words[at + 1])
      }
      commits.push(commit)
      return reply
    },
  }
  return core
}

function mount(rows: number) {
  const core = createCore()
  const root = createRoot(core as unknown as PeachCore, 1 as never)
  const page = (count: number) =>
    createElement(
      'main',
      null,
      count > 0 &&
        createElement(
          'ul',
          null,
          Array.from({ length: count }, (_, at) =>
            createElement('li', { key: at }, `row ${at}`),
          ),
        ),
    )
  root.render(page(rows))
  core.commits.length = 0
  return { commits: core.commits, removeList: () => root.render(page(0)) }
}

for (const platform of ['ios', 'android']) {
  test(`${platform} takes a removed list off the page at once and releases it over later turns`, () => {
    process.env.ONE_PLATFORM = platform
    const { commits, removeList } = mount(120)
    removeList()
    expect(commits.length).toBe(1)
    const [{ removed, released: atOnce }] = commits
    expect(atOnce.length).toBe(0)
    expect(removed.length).toBe(1)
    runTurns()
    const later = commits.slice(1)
    for (const commit of later) {
      expect(commit.removed).toEqual([])
      expect(commit.released.length).toBeLessThanOrEqual(8)
    }
    const released = later.flatMap((commit) => commit.released)
    expect(released).toContain(removed[0])
    expect(released.length).toBe(241)
    expect(new Set(released).size).toBe(released.length)
  })

  test(`${platform} releases a list of a few nodes in the commit that removes it`, () => {
    process.env.ONE_PLATFORM = platform
    const { commits, removeList } = mount(3)
    removeList()
    runTurns()
    expect(commits.length).toBe(1)
    expect(commits[0].removed).toEqual([])
    expect(new Set(commits[0].released).size).toBe(7)
  })
}
