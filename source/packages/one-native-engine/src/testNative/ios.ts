import { randomUUID } from 'node:crypto'
import { mkdir, readFile, rename, rm } from 'node:fs/promises'
import { join, resolve } from 'node:path'
import { setTimeout as sleep } from 'node:timers/promises'
import { framePerformance } from '../../../one-v3/src/testing/performance'
import { xcodeUiEnv } from '../xcodeUiEnv'
import { nativeTestConnection } from './connection'
import { iosTestInput } from './iosInput'
import { recordSimulator } from './recorder'
import {
  command,
  cpuTimeMs,
  fetchStubScript,
  record,
  settleTimeout,
  string,
} from './transport'
import type {
  NativeState,
  OpenOptions,
  TestEvent,
  TestRect,
  TouchSample,
} from '../../../one-v3/src/testing/types'
import type { NativeApp, NativeOptions, TestNode } from './transport'

async function startSampling(device: string, bundleId: string, pid: number) {
  const directory = join(
    await command('xcrun', ['simctl', 'get_app_container', device, bundleId, 'data']),
    'Library/Application Support/OneProfiler',
  )
  await mkdir(directory, { recursive: true })
  const prefix = `one-test-${randomUUID()}`
  async function profiler(action: 'start' | 'stop') {
    const id = randomUUID()
    const input = join(directory, `command-${id}.json`)
    const result = join(directory, `result-${id}.json`)
    await Bun.write(
      input,
      JSON.stringify({
        id,
        action,
        sampleJs: false,
        react: false,
        prefix,
      }),
    )
    await rename(input, join(directory, 'command.json'))
    await command('xcrun', [
      'simctl',
      'notify_post',
      device,
      `dev.one.profiler.command.${bundleId}`,
    ])
    const deadline = performance.now() + 5000
    let raw = ''
    while (!raw.trim() && performance.now() < deadline) {
      raw = await readFile(result, 'utf8').catch((error: unknown) => {
        if (record(error) && error.code === 'ENOENT') return ''
        throw error
      })
      if (!raw.trim()) await sleep(30)
    }
    if (!raw.trim()) throw new Error(`The iOS app did not acknowledge profiler ${action}`)
    const value: unknown = JSON.parse(raw)
    await rm(result, { force: true })
    if (!record(value) || value.ok !== true)
      throw new Error(record(value) ? string(value.error) : 'Invalid iOS profiler result')
    return value.report
  }
  await profiler('start')
  const startCpu = await cpuTimeMs(pid)
  const started = performance.now()
  return async () => {
    const elapsed = performance.now() - started
    const endCpu = await cpuTimeMs(pid)
    const summary = await profiler('stop')
    if (!record(summary) || !record(summary.files) || !string(summary.files.trace))
      throw new Error('The iOS app did not return a frame trace')
    const traceFile = join(directory, prefix + '.trace.json')
    if (summary.files.trace !== traceFile)
      throw new Error('The iOS profiler returned a different capture')
    const trace: unknown = await Bun.file(traceFile).json()
    if (!record(trace) || !Array.isArray(trace.traceEvents))
      throw new Error('Invalid iOS frame trace')
    const frames = trace.traceEvents.flatMap((event: unknown) =>
      record(event) &&
      event.cat === 'frame' &&
      record(event.args) &&
      typeof event.args.deltaMs === 'number' &&
      typeof event.args.intervalMs === 'number'
        ? [{ delta: event.args.deltaMs, interval: event.args.intervalMs }]
        : [],
    )
    const refresh = frames
      .map((frame) => frame.interval)
      .filter((ms) => ms > 0)
      .sort((a, b) => a - b)
    await Promise.all(
      ['.cpuprofile', '.trace.json', '.summary.json'].map((ext) =>
        rm(join(directory, prefix + ext), { force: true }),
      ),
    )
    return framePerformance(
      frames.map((frame) => frame.delta),
      refresh[Math.floor(refresh.length / 2)],
      endCpu - startCpu,
      elapsed,
    )
  }
}

function iosNodes(value: unknown): TestNode[] {
  if (!Array.isArray(value)) throw new Error('Invalid iOS semantic tree')
  return value.map((node: unknown) => {
    if (!record(node)) throw new Error('Invalid iOS semantic node')
    const { id, role, name, text, x, y, width, height } = node
    if (
      typeof id !== 'string' ||
      typeof role !== 'string' ||
      typeof name !== 'string' ||
      typeof text !== 'string' ||
      typeof x !== 'number' ||
      typeof y !== 'number' ||
      typeof width !== 'number' ||
      typeof height !== 'number'
    )
      throw new Error('Invalid iOS semantic node')
    const content = string(node.content)
    return { id, role, name, text, content, x, y, width, height }
  })
}

function isPoint(value: unknown): value is { x: number; y: number } {
  return record(value) && typeof value.x === 'number' && typeof value.y === 'number'
}

function isRect(value: unknown): value is TestRect {
  return (
    record(value) &&
    typeof value.width === 'number' &&
    typeof value.height === 'number' &&
    isPoint(value)
  )
}

function iosState(value: unknown): NativeState {
  if (!record(value) || typeof value.route !== 'string')
    throw new Error('Invalid iOS route state')
  const { route, keyboardFrame, menu, element } = value
  if (keyboardFrame !== null && !isRect(keyboardFrame))
    throw new Error('Invalid iOS keyboard frame')
  let items: string[] | undefined
  if (menu !== null) {
    if (
      !record(menu) ||
      !Array.isArray(menu.items) ||
      !menu.items.every((item: unknown) => typeof item === 'string')
    )
      throw new Error('Invalid iOS menu items')
    items = menu.items
  }
  let details: NativeState['element'] = null
  if (element !== null) {
    if (!record(element)) throw new Error('Invalid iOS element state')
    const { focused, selection, scrollOffset } = element
    if (focused !== null && typeof focused !== 'boolean')
      throw new Error('Invalid iOS focus state')
    if (scrollOffset !== null && !isPoint(scrollOffset))
      throw new Error('Invalid iOS scroll offset')
    let range: NonNullable<NativeState['element']>['selection'] = null
    if (selection !== null) {
      if (!record(selection)) throw new Error('Invalid iOS selection')
      const { start, end, rects } = selection
      if (
        typeof start !== 'number' ||
        typeof end !== 'number' ||
        !Array.isArray(rects) ||
        !rects.every(isRect)
      )
        throw new Error('Invalid iOS selection')
      range = { start, end, rects }
    }
    details = { focused, scrollOffset, selection: range }
  }
  return {
    route,
    keyboardFrame,
    menu: items ? { items } : null,
    element: details,
  }
}

function isTestEvent(value: unknown): value is TestEvent {
  return (
    record(value) &&
    ((value.type === 'navigation' && typeof value.route === 'string') ||
      (value.type === 'haptic' &&
        (value.kind === 'impact' ||
          value.kind === 'selection' ||
          value.kind === 'notification')))
  )
}

export async function iosTarget(config: NativeOptions) {
  if (!config.device) throw new Error('The iOS target requires --device <simulator UDID>')
  const device = config.device
  const uiEnv = xcodeUiEnv()
  const sim = (...args: string[]) => command('xcrun', ['simctl', ...args])
  let bundle = config.bundleId
  if (config.app) {
    const app = resolve(config.app)
    const found = await command('plutil', [
      '-extract',
      'CFBundleIdentifier',
      'raw',
      join(app, 'Info.plist'),
    ])
    if (bundle && bundle !== found)
      throw new Error('--bundle-id does not match the iOS app')
    bundle = found
    await sim('install', device, app)
  }
  if (!bundle) throw new Error('The iOS target requires --app or --bundle-id')
  const bundleId = bundle
  async function launch(script: string | undefined) {
    const connection = nativeTestConnection('iOS')
    let running = false
    async function close() {
      await connection.close()
      if (running) {
        try {
          await sim('terminate', device, bundleId)
        } catch (error) {
          if (
            !(
              error instanceof Error &&
              error.message.includes('found nothing to terminate')
            )
          )
            throw error
        }
      }
    }
    try {
      const output = await command(
        'xcrun',
        ['simctl', 'launch', '--terminate-running-process', device, bundleId],
        undefined,
        {
          ...uiEnv,
          SIMCTL_CHILD_ONE_SIMULATOR_TEST_URL: connection.url,
          SIMCTL_CHILD_ONE_SIMULATOR_TEST_SCRIPT: script,
        },
      )
      running = true
      const pid = Number(/:\s*(\d+)\s*$/.exec(output)?.[1])
      if (!Number.isSafeInteger(pid) || pid <= 0)
        throw new Error('Could not read the simulator app PID')
      await connection.ready()
      if (script) {
        const state = await connection.request('state')
        if (!record(state) || !state.ranScript)
          throw new Error(
            `${bundleId} cannot take fetch responses. Build it with this version of One`,
          )
      }
      return { pid, connection, close, script }
    } catch (error) {
      await close()
      throw error
    }
  }

  let active: Awaited<ReturnType<typeof launch>> | undefined
  let input: Awaited<ReturnType<typeof iosTestInput>> | undefined
  async function closeApp() {
    const app = active
    active = undefined
    await app?.close()
  }

  return {
    async close() {
      try {
        await input?.close()
      } finally {
        await closeApp()
      }
    },
    async open(options: OpenOptions): Promise<NativeApp> {
      const path = options.path ?? '/'
      if (path !== '/' && !config.scheme) throw new Error('Native paths require --scheme')
      const prior = options.appearance ? await sim('ui', device, 'appearance') : undefined
      if (options.appearance && prior !== 'light' && prior !== 'dark')
        throw new Error('Could not read the simulator appearance')
      if (options.appearance) await sim('ui', device, 'appearance', options.appearance)
      async function restore() {
        try {
          if (!config.scheme) await closeApp()
        } finally {
          if (prior) await sim('ui', device, 'appearance', prior)
        }
      }
      try {
        const script = options.fetch && fetchStubScript(options.fetch)
        if (active && active.script !== script) await closeApp()
        const starting = !active
        const app = (active ??= await launch(script))
        let completedTouches = 0
        const inputCounts = async (): Promise<number[]> => {
          const counts = await app.connection.request('inputCounts')
          if (
            !Array.isArray(counts) ||
            typeof counts[2] !== 'number' ||
            typeof counts[3] !== 'number'
          )
            throw new Error('Invalid iOS input counts')
          return counts
        }
        // a tap or a new route waits for motion alone, so an image that never loads fails neither
        const settle = async (route?: string, timeoutMs = 5000, images = false) => {
          try {
            await app.connection.request(
              'settle',
              { afterCompletedTouches: completedTouches, route, images },
              timeoutMs,
            )
          } catch (error) {
            const observed = await app.connection.request('state').catch(() => undefined)
            if (!record(observed)) throw error
            const counts = await inputCounts()
            const left =
              string(observed.unsettled) ||
              (counts[2] + counts[3] < completedTouches
                ? 'the touch to end'
                : 'the app to stay still')
            const elsewhere = route !== undefined && route !== string(observed.route)
            throw new Error(
              settleTimeout(
                timeoutMs,
                elsewhere ? `${route} (at ${string(observed.route)})` : left,
              ),
              { cause: error },
            )
          }
        }
        if (starting) await settle()
        await app.connection.request('resetEvents')
        if (config.scheme) {
          await app.connection.request('openURL', {
            url: `${config.scheme}:///`,
            reset: true,
          })
          // an app's root route may redirect, so the reset waits for idle, not for route "/"
          await settle()
          if (path !== '/') {
            await app.connection.request('openURL', { url: `${config.scheme}://${path}` })
            await settle(path)
          }
        }
        const performance = config.fps
          ? await startSampling(device, bundleId, app.pid)
          : undefined
        let sample: ReturnType<NonNullable<typeof performance>> | undefined
        const stopSampling = performance && (() => (sample ??= performance()))
        const touch = async (samples: readonly TouchSample[]) => {
          input ??= await iosTestInput(device)
          const counts = await inputCounts()
          completedTouches =
            Math.max(completedTouches, counts[2] + counts[3]) +
            samples.filter(({ phase }) => phase === 'up' || phase === 'cancel').length
          await input.touch(samples)
          const final = samples.at(-1)
          if (final?.phase === 'cancel') {
            try {
              await app.connection.request('cancelTouch')
            } finally {
              await input.touch([{ ...final, phase: 'up', atMs: 0 }])
            }
          }
        }
        const tap = async (node: TestNode) => {
          const x = node.x + node.width / 2
          const y = node.y + node.height / 2
          await touch([
            { pointerId: 1, phase: 'down', x, y, atMs: 0 },
            { pointerId: 1, phase: 'up', x, y, atMs: 80 },
          ])
          await settle()
        }
        return {
          snapshot: async () => iosNodes(await app.connection.request('snapshot')),
          settle: (timeoutMs) => settle(undefined, timeoutMs, true),
          tap,
          async screenshot(file) {
            await sim('io', device, 'screenshot', '--type=png', file)
          },
          record: (file) => recordSimulator(device, file),
          interactions: {
            touch,
            native: async (testId) =>
              iosState(await app.connection.request('state', { testId })),
            async events() {
              const events = await app.connection.request('events')
              if (!Array.isArray(events) || !events.every(isTestEvent))
                throw new Error('Invalid iOS test events')
              return events
            },
          },
          performance: stopSampling,
          async close() {
            try {
              await stopSampling?.()
            } finally {
              await restore()
            }
          },
          async fill(node, text) {
            await tap(node)
            await app.connection.request('fill', { text })
          },
        }
      } catch (error) {
        try {
          await closeApp()
        } finally {
          await restore()
        }
        throw error
      }
    },
  }
}
