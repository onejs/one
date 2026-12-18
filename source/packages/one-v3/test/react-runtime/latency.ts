// input latency under load, paired stock React vs One on the memory host.
// patterns mirror the app surfaces that must stay responsive at 120hz:
// a home roster whose rows keep updating while it scrolls, a streaming
// chat list with a live spinner, a pip opening over a busy list, and a
// tab switch into heavy content. every pattern starts heavy transition
// work, queues one urgent input on a timer (as a real tap arrives), and
// records when that input commits relative to the heavy work finishing.
//
//   bun packages/one-v3/test/react-runtime/latency.ts [trials] [stock|one]
//
// one json line per renderer and pattern: input-to-commit and timer
// delay distributions, how often the input committed before the heavy
// work, heavy completion time, and row renders per data tick (fan-out).
import { createElement, memo, startTransition, useState, type ReactNode } from 'react'
import { memoryContainer, textContent, type MemoryContainer } from './memory'
import { createOneRoot } from './one'
import { createStockRoot } from './stock'

const trials = Number(process.argv[2] ?? 8)
if (!Number.isSafeInteger(trials) || trials < 1)
  throw new Error('expected a positive trial count')
const arm = process.argv[3]
if (arm && arm !== 'stock' && arm !== 'one') throw new Error('expected stock or one')

// the slice of both roots the patterns drive: render plus a sync flush
type Root = {
  render: (children: ReactNode) => unknown
  flush: (work: () => void) => unknown
}
const renderers: Array<[string, (container: MemoryContainer) => Root, string]> = [
  ['react-19.3', createStockRoot, 'stock'],
  ['one', createOneRoot, 'one'],
]

function spin(ms: number) {
  const start = performance.now()
  while (performance.now() - start < ms) {}
}

function percentile(values: number[], p: number): number | null {
  if (!values.length) return null
  const sorted = [...values].sort((a, b) => a - b)
  return sorted[
    Math.min(sorted.length, Math.max(1, Math.ceil((p / 100) * sorted.length))) - 1
  ]!
}

type Observation = {
  timerDelayMs: number
  inputToCommitMs: number
  heavyMs: number
  interrupted: boolean
  rendersPerTick: number | null
}

// observe commits until `done` text appears; record when `input` text
// first commits and whether that beat the heavy `ready` text.
function observe(
  container: MemoryContainer,
  input: string,
  ready: string,
  queuedAt: () => number,
  timeoutMs = 10_000,
) {
  const started = performance.now()
  let inputAt: number | null = null
  let readyAt: number | null = null
  const done = Promise.withResolvers<void>()
  const timer = setTimeout(
    () => done.reject(new Error(`timed out waiting for ${ready}`)),
    timeoutMs,
  )
  container.notify = () => {
    const text = textContent(container)
    const now = performance.now()
    if (inputAt === null && text.includes(input)) inputAt = now
    if (readyAt === null && text.includes(ready)) readyAt = now
    if (inputAt !== null && readyAt !== null) {
      clearTimeout(timer)
      container.notify = null
      done.resolve()
    }
  }
  return done.promise.then(() => ({
    inputAt: inputAt!,
    readyAt: readyAt!,
    started,
    queuedAt: queuedAt(),
  }))
}

// queue the urgent input on a zero timer the first time heavy work
// renders, exactly the bench tap protocol: the delay until that timer
// runs is itself a starvation reading.
function tapOnFirstRender(root: Root, tap: () => void) {
  let queued = false
  let queuedAt = 0
  let firedAt = 0
  return {
    poke() {
      if (queued) return
      queued = true
      queuedAt = performance.now()
      setTimeout(() => {
        firedAt = performance.now()
        root.flush(tap)
      }, 0)
    },
    queuedAt: () => queuedAt,
    timerDelayMs: () => firedAt - queuedAt,
  }
}

const el = createElement

function finish(
  watched: { inputAt: number; readyAt: number; started: number; queuedAt: number },
  tap: ReturnType<typeof tapOnFirstRender>,
  rendersPerTick: number | null,
): Observation {
  return {
    timerDelayMs: tap.timerDelayMs(),
    inputToCommitMs: watched.inputAt - watched.queuedAt,
    heavyMs: watched.readyAt - watched.started,
    interrupted: watched.inputAt < watched.readyAt,
    rendersPerTick,
  }
}

// home roster: chip-heavy rows over a 600-session roster, one session
// changing per data tick, a 40-row visible window, tap selects a row.
async function homeRoster(createRoot: (c: MemoryContainer) => Root) {
  const container = memoryContainer()
  const root = createRoot(container)
  const renders = { count: 0 }
  let setRoster: (
    fn: (
      rows: Array<{ id: number; status: number }>,
    ) => Array<{ id: number; status: number }>,
  ) => void = () => {}
  let setSelected: (value: string) => void = () => {}
  let setTicks: (fn: (value: number) => number) => void = () => {}
  const tap = tapOnFirstRender(root, () => setSelected('tapped'))
  const Row = memo(function Row({ row }: { row: { id: number; status: number } }) {
    renders.count++
    spin(0.01)
    return el(
      'li',
      null,
      el('b', null, `s${row.id}`),
      el('i', null, `st${row.status}`),
      el('em', null, '2m'),
      el('u', null, 'air'),
      el('s', null, 'sol'),
    )
  })
  function Scene() {
    const [roster, updateRoster] = useState(() =>
      Array.from({ length: 600 }, (_, id) => ({ id, status: 0 })),
    )
    const [selected, select] = useState('none')
    const [ticks, updateTicks] = useState(0)
    setRoster = updateRoster
    setSelected = select
    setTicks = updateTicks
    if (ticks > 0) tap.poke()
    return el(
      'main',
      null,
      el('h1', null, `sel:${selected} ticks:${ticks}`),
      el(
        'ul',
        null,
        roster.slice(0, 40).map((row) => el(Row, { key: row.id, row })),
      ),
    )
  }
  root.flush(() => root.render(el(Scene)))
  const rendersBefore = renders.count
  const watched = observe(container, 'sel:tapped', 'ticks:6', tap.queuedAt)
  let tick = 0
  const stream = setInterval(() => {
    tick++
    const id = (tick * 7) % 40
    startTransition(() => {
      setRoster((rows) =>
        rows.map((row) => (row.id === id ? { ...row, status: tick } : row)),
      )
      setTicks((value) => value + 1)
    })
    if (tick >= 6) clearInterval(stream)
  }, 8)
  try {
    const result = await watched
    return finish(result, tap, (renders.count - rendersBefore) / 6)
  } finally {
    clearInterval(stream)
    root.flush(() => root.render(null))
  }
}

// chat stream (the control that feels smooth): plain message rows,
// tokens appending as transitions, a spinner ticking on its own state,
// send is the urgent input.
async function chatStream(createRoot: (c: MemoryContainer) => Root) {
  const container = memoryContainer()
  const root = createRoot(container)
  const renders = { count: 0 }
  let append: (text: string) => void = () => {}
  let send: () => void = () => {}
  let spinnerInterval: ReturnType<typeof setInterval> | undefined
  const tap = tapOnFirstRender(root, () => send())
  const Message = memo(function Message({ text }: { text: string }) {
    renders.count++
    spin(0.005)
    return el('li', null, text)
  })
  function Scene() {
    const [messages, setMessages] = useState<string[]>(() =>
      Array.from({ length: 250 }, (_, i) => `m${i}`),
    )
    const [spinTick, setSpinTick] = useState(0)
    if (spinnerInterval === undefined)
      spinnerInterval = setInterval(() => setSpinTick((value) => value + 1), 16)
    append = (text) => startTransition(() => setMessages((all) => [...all, text]))
    send = () => setMessages((all) => [...all, 'mine'])
    if (messages.length > 250) tap.poke()
    return el(
      'main',
      null,
      el('h1', null, `spin:${spinTick % 4} n:${messages.length}`),
      el(
        'ul',
        null,
        messages.map((text, key) => el(Message, { key, text })),
      ),
    )
  }
  root.flush(() => root.render(el(Scene)))
  const rendersBefore = renders.count
  const watched = observe(container, 'mine', 'tok8', tap.queuedAt)
  let token = 0
  const stream = setInterval(() => {
    token++
    append(`tok${token}`)
    if (token >= 8) clearInterval(stream)
  }, 10)
  try {
    const result = await watched
    return finish(result, tap, (renders.count - rendersBefore) / 8)
  } finally {
    clearInterval(stream)
    clearInterval(spinnerInterval)
    root.flush(() => root.render(null))
  }
}

// pip: heavy overlay content mounts as a transition over a busy list;
// the urgent input selects inside the pip while it is still opening.
async function pipOpen(createRoot: (c: MemoryContainer) => Root) {
  const container = memoryContainer()
  const root = createRoot(container)
  let open: () => void = () => {}
  let select: () => void = () => {}
  const tap = tapOnFirstRender(root, () => select())
  function PipRow({ index }: { index: number }) {
    tap.poke()
    spin(0.03)
    return el('li', null, index === 249 ? 'pip-end' : `pip${index}`)
  }
  function Scene() {
    const [isOpen, setOpen] = useState(false)
    const [pipSel, setPipSel] = useState('none')
    open = () => setOpen(true)
    select = () => setPipSel('tapped')
    return el(
      'main',
      null,
      el('h1', null, `pipSel:${pipSel}`),
      el(
        'ul',
        null,
        Array.from({ length: 60 }, (_, key) => el('li', { key }, `bg${key}`)),
      ),
      isOpen
        ? el(
            'ul',
            null,
            Array.from({ length: 250 }, (_, key) => el(PipRow, { key, index: key })),
          )
        : null,
    )
  }
  root.flush(() => root.render(el(Scene)))
  const watched = observe(container, 'pipSel:tapped', 'pip-end', tap.queuedAt)
  startTransition(open)
  try {
    return finish(await watched, tap, null)
  } finally {
    root.flush(() => root.render(null))
  }
}

// tab switch: the destination tab is heavy content mounted as a
// transition; the follow-up input highlights inside it immediately.
async function tabSwitch(createRoot: (c: MemoryContainer) => Root) {
  const container = memoryContainer()
  const root = createRoot(container)
  let show: () => void = () => {}
  let highlight: () => void = () => {}
  const tap = tapOnFirstRender(root, () => highlight())
  function TabRow({ index }: { index: number }) {
    tap.poke()
    spin(0.02)
    return el('li', null, index === 499 ? 'tabB-end' : `b${index}`)
  }
  function Scene() {
    const [tab, setTab] = useState('A')
    const [hl, setHl] = useState('none')
    show = () => setTab('B')
    highlight = () => setHl('tapped')
    return el(
      'main',
      null,
      el('h1', null, `tab:${tab} hl:${hl}`),
      tab === 'B'
        ? el(
            'ul',
            null,
            Array.from({ length: 500 }, (_, key) => el(TabRow, { key, index: key })),
          )
        : el('p', null, 'tabA'),
    )
  }
  root.flush(() => root.render(el(Scene)))
  const watched = observe(container, 'hl:tapped', 'tabB-end', tap.queuedAt)
  startTransition(show)
  try {
    return finish(await watched, tap, null)
  } finally {
    root.flush(() => root.render(null))
  }
}

const patterns: Array<
  [string, (createRoot: (c: MemoryContainer) => Root) => Promise<Observation>]
> = [
  ['home-roster', homeRoster],
  ['chat-stream', chatStream],
  ['pip-open', pipOpen],
  ['tab-switch', tabSwitch],
]

for (const [renderer, createRoot, entry] of renderers) {
  if (arm && entry !== arm) continue
  for (const [pattern, run] of patterns) {
    const samples: Observation[] = []
    for (let trial = 0; trial < trials; trial++) samples.push(await run(createRoot))
    const column = (pick: (sample: Observation) => number) => samples.map(pick)
    console.log(
      JSON.stringify({
        renderer,
        pattern,
        trials,
        interrupted: samples.filter((sample) => sample.interrupted).length,
        inputToCommitP50Ms: percentile(
          column((s) => s.inputToCommitMs),
          50,
        ),
        inputToCommitP95Ms: percentile(
          column((s) => s.inputToCommitMs),
          95,
        ),
        inputToCommitMaxMs: Math.max(...column((s) => s.inputToCommitMs)),
        timerDelayP95Ms: percentile(
          column((s) => s.timerDelayMs),
          95,
        ),
        heavyP50Ms: percentile(
          column((s) => s.heavyMs),
          50,
        ),
        rendersPerTick:
          samples[0]?.rendersPerTick === null || samples[0]?.rendersPerTick === undefined
            ? null
            : percentile(
                samples.flatMap((s) =>
                  s.rendersPerTick === null ? [] : [s.rendersPerTick],
                ),
                50,
              ),
      }),
    )
  }
}
