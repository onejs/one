// drives the engine's ScrollView in the headless runtime with scripted touches
// on a stepped clock, then replays the same touches through the core's
// ScrollGesture, and fails unless every event leaves the same offset. with
// --core <closure binary> every scenario also replays through the core abi's
// scroll node, pointer input and frames. a scenario with an inner list nests a
// vertical ScrollView in the outer one and replays through the core abi only,
// requiring both offsets after every event.
// bun --preload ./test/bun-react-native-seam.ts packages/peach-engine/core-abi/input/surface-parity.ts [--core <binary>]
import { spawnSync } from 'node:child_process'
import React from 'react'
import { ScrollView } from '../../src/components/ScrollView'
import { getNativeScrollDebugState } from '../../src/engine/scroll-inspection'
import { View } from '../../src/headless/react-native'
import { HeadlessRnxRuntime } from '../../src/headless/runtime'
import { ensureShellEngineConfig } from '../../src/render-worker/shell-engine-config'
import { publishDeviceSpec } from '../../src/settings/device-spec-bus'
import { getDevice } from '../../src/settings/devices'
import { findNativeSlotByIdentifier } from '../../src/test-bridge'
import { loadEngineCanvasKit } from '../../test/engine-canvaskit'
import { runParityBinary } from './parity-binary'
import type {} from '../../src/engine/canvaskit-wasm-surface'

type Point = readonly [number, number]
type Event =
  | { type: 'down' | 'move' | 'up' | 'cancel'; x: number; y: number; t: number }
  | { type: 'frame'; t: number }

interface Props {
  horizontal?: boolean
  bounces?: boolean
  alwaysBounceVertical?: boolean
  pagingEnabled?: boolean
  directionalLockEnabled?: boolean
  decelerationRate?: 'normal' | 'fast' | number
  snapToInterval?: number
}

interface Scenario {
  name: string
  props: Props
  rows: number
  // a vertical ScrollView `height` tall with `rows` rows, below a `top` tall
  // header and above the outer rows
  inner?: { top: number; height: number; rows: number }
  events: Event[]
}

const FRAME = 1000 / 60

// a touch script on the stepped clock: each gesture presses, moves once per
// frame along its points, lifts after `liftMs`, then frames run for `coastMs`
class Script {
  t = 10_000
  events: Event[] = []

  frames(ms: number, dt = FRAME): this {
    for (const end = this.t + ms; this.t + dt <= end + 1e-9; ) {
      this.t += dt
      this.events.push({ type: 'frame', t: this.t })
    }
    return this
  }

  gesture(
    points: readonly Point[],
    opts: {
      dt?: number | (() => number)
      liftMs?: number
      cancel?: boolean
      coastMs?: number
    } = {},
  ): this {
    const step = () => (typeof opts.dt === 'function' ? opts.dt() : (opts.dt ?? FRAME))
    const [first, ...rest] = points
    this.events.push({ type: 'down', x: first[0], y: first[1], t: this.t })
    let last = first
    for (const point of rest) {
      this.t += step()
      this.events.push({ type: 'frame', t: this.t })
      this.events.push({ type: 'move', x: point[0], y: point[1], t: this.t })
      last = point
    }
    this.t += opts.liftMs ?? FRAME
    this.events.push({
      type: opts.cancel ? 'cancel' : 'up',
      x: last[0],
      y: last[1],
      t: this.t,
    })
    return this.frames(opts.coastMs ?? 2500)
  }
}

const line = (from: Point, to: Point, steps: number): Point[] =>
  Array.from({ length: steps + 1 }, (_, i) => [
    from[0] + ((to[0] - from[0]) * i) / steps,
    from[1] + ((to[1] - from[1]) * i) / steps,
  ])

let seed = 7
const random = () => {
  seed = (seed * 16807) % 2147483647
  return seed / 2147483647
}

function scenarios(): Scenario[] {
  return [
    {
      name: 'fling up',
      props: {},
      rows: 60,
      events: new Script().gesture(line([160, 420], [160, 120], 12)).events,
    },
    {
      name: 'fling down into the top',
      props: {},
      rows: 60,
      events: new Script()
        .gesture(line([160, 420], [160, 240], 8), { coastMs: 400 })
        .gesture(line([160, 80], [160, 420], 10)).events,
    },
    {
      name: 'slow drag then hold',
      props: {},
      rows: 60,
      events: new Script().gesture(line([160, 400], [160, 300], 10), { liftMs: 300 })
        .events,
    },
    {
      name: 'fling into the end',
      props: {},
      rows: 15,
      events: new Script().gesture(line([160, 440], [160, 40], 8)).events,
    },
    {
      name: 'fast deceleration',
      props: { decelerationRate: 'fast' },
      rows: 60,
      events: new Script().gesture(line([160, 420], [160, 120], 12)).events,
    },
    {
      name: 'paging',
      props: { pagingEnabled: true },
      rows: 60,
      events: new Script()
        .gesture(line([160, 400], [160, 250], 15), { liftMs: 120 })
        .gesture(line([160, 400], [160, 330], 4)).events,
    },
    {
      name: 'snap to interval',
      props: { snapToInterval: 80 },
      rows: 60,
      events: new Script().gesture(line([160, 420], [160, 200], 9)).events,
    },
    {
      name: 'uneven 120 Hz moves',
      props: {},
      rows: 60,
      events: new Script().gesture(line([160, 440], [160, 140], 30), {
        dt: () => 4 + random() * 9,
        liftMs: 6,
      }).events,
    },
    {
      name: 'repeated flicks and a catching tap',
      props: {},
      rows: 300,
      events: new Script()
        .gesture(line([160, 420], [160, 160], 6), { coastMs: 250 })
        .gesture(line([160, 420], [160, 160], 6), { coastMs: 250 })
        .gesture(line([160, 420], [160, 160], 6), { coastMs: 250 })
        .gesture(line([160, 420], [160, 160], 6), { coastMs: 300 })
        .gesture(
          [
            [160, 300],
            [161, 301],
          ],
          { liftMs: 60, coastMs: 600 },
        ).events,
    },
    {
      name: 'cancel while overscrolled',
      props: {},
      rows: 60,
      events: new Script()
        .gesture(line([160, 400], [160, 340], 6), { liftMs: 300, coastMs: 100 })
        .gesture(line([160, 100], [160, 300], 10), { cancel: true }).events,
    },
    {
      name: 'no bounce',
      props: { bounces: false },
      rows: 60,
      events: new Script()
        .gesture(line([160, 100], [160, 300], 10))
        .gesture(line([160, 420], [160, 160], 6)).events,
    },
    {
      name: 'short content bounce',
      props: { alwaysBounceVertical: true },
      rows: 3,
      events: new Script().gesture(line([160, 300], [160, 100], 6)).events,
    },
    {
      name: 'horizontal fling',
      props: { horizontal: true },
      rows: 30,
      events: new Script().gesture(line([300, 240], [40, 250], 10)).events,
    },
    {
      name: 'diagonal start outside the cone',
      props: {},
      rows: 60,
      events: new Script().gesture([
        [160, 400],
        [175, 396],
        [190, 392],
        [192, 370],
        [194, 330],
        [196, 280],
        [198, 230],
      ]).events,
    },
    {
      name: 'nested: pull an inner list down at its top, then up',
      props: {},
      rows: 20,
      inner: { top: 100, height: 200, rows: 10 },
      events: new Script()
        .gesture(line([160, 150], [160, 290], 8), { coastMs: 1500 })
        .gesture(line([160, 280], [160, 160], 6)).events,
    },
    {
      name: 'nested: scroll an inner list, then back past its top',
      props: {},
      rows: 20,
      inner: { top: 100, height: 200, rows: 10 },
      events: new Script()
        .gesture(line([160, 280], [160, 160], 6), { coastMs: 1500 })
        .gesture(line([160, 120], [160, 290], 10)).events,
    },
    {
      name: 'nested: an inner list at its end hands the drag on',
      props: {},
      rows: 20,
      inner: { top: 100, height: 200, rows: 4 },
      events: new Script()
        .gesture(line([160, 290], [160, 110], 9), { coastMs: 1500 })
        .gesture(line([160, 290], [160, 130], 8)).events,
    },
    {
      name: 'directional lock',
      props: { directionalLockEnabled: true },
      rows: 60,
      events: new Script().gesture(line([160, 420], [190, 140], 10)).events,
    },
  ]
}

function App({ props, rows, inner }: Scenario) {
  const horizontal = props.horizontal === true
  const row = (key: string, i: number) =>
    React.createElement(View, {
      key,
      style: { height: 80, backgroundColor: i % 2 ? '#ddd' : '#fff' },
    })
  if (inner)
    return React.createElement(
      ScrollView,
      { testID: 'outer-scroll', style: { width: 320, height: 480 }, ...props },
      React.createElement(View, { key: 'top', style: { height: inner.top } }),
      React.createElement(
        ScrollView,
        { key: 'inner', testID: 'inner-scroll', style: { height: inner.height } },
        ...Array.from({ length: inner.rows }, (_, i) => row(`inner${i}`, i)),
      ),
      ...Array.from({ length: rows }, (_, i) => row(`row${i}`, i)),
    )
  return React.createElement(
    ScrollView,
    { testID: 'outer-scroll', style: { width: 320, height: 480 }, ...props },
    ...Array.from({ length: rows }, (_, i) =>
      React.createElement(View, {
        key: i,
        style: horizontal
          ? { width: 80, height: 480, backgroundColor: i % 2 ? '#ddd' : '#fff' }
          : { height: 80, backgroundColor: i % 2 ? '#ddd' : '#fff' },
      }),
    ),
  )
}

const rateTokens = (rate: Props['decelerationRate']) =>
  rate === undefined
    ? [0, 0]
    : rate === 'normal'
      ? [1, 0]
      : rate === 'fast'
        ? [2, 0]
        : [3, rate]
const typeCode = { down: 0, move: 1, up: 2, cancel: 3, frame: 4 } as const

await ensureShellEngineConfig()
const canvasKit = await loadEngineCanvasKit()
const coreFlag = process.argv.indexOf('--core')
const coreBinary = coreFlag >= 0 ? process.argv[coreFlag + 1] : undefined
const lines: string[] = []
const expected: { name: string; offsets: number[] }[] = []
// nested scenarios, which the standalone gesture replay cannot drive
const nestedLines: string[] = []
const nestedExpected: typeof expected = []

for (const device of ['iphone-16', 'pixel-8'] as const) {
  const spec = getDevice(device)
  publishDeviceSpec({ ...spec, width: 320, height: 480 })
  for (const scenario of scenarios()) {
    if (device === 'pixel-8' && scenario.props.directionalLockEnabled) continue
    const runtime = await HeadlessRnxRuntime.create({
      canvasKit,
      createElement: () => React.createElement(App, scenario),
      width: 320,
      height: 480,
      pixelRatio: spec.scale,
    })
    try {
      const readScroll = (testID: string) => {
        const node = findNativeSlotByIdentifier(runtime.root, testID)
        if (!node) throw new Error(`${scenario.name}: no ${testID} view mounted`)
        return () => {
          const state = getNativeScrollDebugState(node.slot, node.meta)
          if (!state) throw new Error(`${scenario.name}: no ${testID} scroll state`)
          return state
        }
      }
      const readOuter = readScroll('outer-scroll')
      const readInner = scenario.inner ? readScroll('inner-scroll') : undefined
      const horizontal = scenario.props.horizontal === true
      const geometry = readOuter()
      const offsets: number[] = []
      for (const event of scenario.events) {
        if (event.type === 'frame') {
          await runtime.run([{ type: 'flushFrames', now: event.t }])
        } else {
          runtime.dispatchPointer(event.type, event.x, event.y, {
            pointerId: 1,
            now: event.t,
          })
          await runtime.run([{ type: 'flushFrames', now: event.t }])
        }
        offsets.push(readOuter().offset)
        if (readInner) offsets.push(readInner().offsetY)
      }
      const events = scenario.events.flatMap((event) =>
        event.type === 'frame'
          ? [typeCode.frame, 0, 0, event.t]
          : [typeCode[event.type], event.x, event.y, event.t],
      )
      if (scenario.inner) {
        nestedExpected.push({ name: `${device} ${scenario.name}`, offsets })
        const { top, height, rows: innerRows } = scenario.inner
        nestedLines.push(
          [
            'N',
            spec.platform === 'android' ? 2 : 1,
            spec.scale,
            geometry.viewportWidth,
            geometry.viewportHeight,
            top,
            height,
            innerRows * 80,
            scenario.rows * 80,
            scenario.events.length,
            ...events,
          ].join(' '),
        )
        continue
      }
      expected.push({
        name: `${device} ${scenario.name}`,
        offsets,
      })
      const p = scenario.props
      lines.push(
        [
          'G',
          spec.platform === 'android' ? 2 : 1,
          spec.scale,
          horizontal ? 1 : 0,
          p.bounces === false ? 0 : 1,
          p.alwaysBounceVertical === undefined ? -1 : p.alwaysBounceVertical ? 1 : 0,
          p.pagingEnabled ? 1 : 0,
          p.directionalLockEnabled ? 1 : 0,
          ...rateTokens(p.decelerationRate),
          p.snapToInterval ?? NaN,
          geometry.viewportWidth,
          geometry.viewportHeight,
          horizontal ? geometry.contentWidth : geometry.contentHeight,
          geometry.minOffset,
          geometry.maxOffset,
          scenario.events.length,
          ...events,
        ].join(' '),
      )
    } finally {
      await runtime.dispose()
    }
  }
}

let failures = 0
function compare(label: string, scenarios: typeof expected, output: string[]) {
  scenarios.forEach((scenario, index) => {
    const name = `${label} ${scenario.name}`
    const actual = output[index].trim().split(/\s+/).map(Number)
    const at = scenario.offsets.findIndex(
      (value, i) => !(Math.abs(value - actual[i]) <= 1e-9 * Math.max(1, Math.abs(value))),
    )
    const moved = scenario.offsets.some((value) => value !== scenario.offsets[0])
    // a scenario that never moves proves nothing about momentum
    if (at === -1 && (moved || scenario.name.endsWith('short content bounce'))) {
      console.log(
        `ok   ${name}: ${scenario.offsets.length} events, rest ${scenario.offsets.at(-1)}`,
      )
      return
    }
    failures++
    console.log(
      moved
        ? `FAIL ${name}: event ${at} expected ${scenario.offsets[at]} got ${actual[at]}\n  engine ${scenario.offsets.slice(Math.max(0, at - 3), at + 6).join(' ')}\n  core   ${actual.slice(Math.max(0, at - 3), at + 6).join(' ')}`
        : `FAIL ${name}: the engine never scrolled`,
    )
  })
}

compare('gesture', expected, await runParityBinary(lines))
if (coreBinary) {
  const result = spawnSync(coreBinary, ['--scroll'], {
    input: [...lines, ...nestedLines].join('\n') + '\n',
    encoding: 'utf8',
  })
  if (result.status !== 0)
    throw new Error(`core replay exited ${result.status}: ${result.stderr}`)
  compare('abi', [...expected, ...nestedExpected], result.stdout.trimEnd().split('\n'))
}
console.log(
  JSON.stringify({
    scenarios: expected.length + (coreBinary ? nestedExpected.length : 0),
    core: Boolean(coreBinary),
    failures,
  }),
)
process.exit(failures === 0 ? 0 : 1)
