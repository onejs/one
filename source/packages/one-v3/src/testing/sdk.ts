import { AssertionError, deepStrictEqual, strictEqual } from 'node:assert'
import { describeAccessibility } from './accessibility'
import { testTargets } from './types'
import type {
  Clock,
  Driver,
  Expectation,
  Locator,
  OpenOptions,
  Selector,
  TestApp,
  TestCase,
  TestPoint,
  TestRect,
  TestTarget,
  TouchSample,
  TouchStep,
} from './types'

export type {
  Clock,
  Locator,
  NativeState,
  OpenOptions,
  TestApp,
  TestEvent,
  TestPoint,
  TestRect,
  TestTarget,
  TouchStep,
} from './types'

type TestSession = {
  tests: TestCase[]
  target?: TestTarget
  open?: (options: OpenOptions) => Promise<Driver>
  // the file a named capture of the running test goes to
  capture?: (name: string) => Promise<string>
}
const sessionKey = Symbol.for('one.test.session')
const roleDiagnostics = new WeakMap<Locator, () => Promise<string>>()
const sources = new WeakMap<
  Locator,
  { selector: Selector; clock: Clock; virtual: boolean }
>()

export function testSession(session?: TestSession): TestSession {
  const globals: typeof globalThis & { [sessionKey]?: TestSession } = globalThis
  if (session) globals[sessionKey] = session
  const active = globals[sessionKey]
  if (!active) throw new Error('Run this file with one test')
  return active
}

export function test(
  name: string,
  run: TestCase['run'],
  { targets }: { targets?: readonly TestTarget[] } = {},
) {
  const session = testSession()
  if (session.open) throw new Error('Declare tests at the top level of the test file')
  if (
    targets &&
    (!Array.isArray(targets) || targets.some((target) => !testTargets.includes(target)))
  )
    throw new Error('Unknown one test target in the test declaration')
  if (session.tests.some((entry) => entry.name === name))
    throw new Error(`Duplicate test name: ${name}`)
  session.tests.push({ name, run, targets })
}

export async function open(options: OpenOptions | string = {}): Promise<TestApp> {
  const { open: start, capture, target } = testSession()
  if (!start || !capture) throw new Error('Call open inside a test')
  const driver = await start(typeof options === 'string' ? { path: options } : options)
  const selectors = new WeakMap<Locator, Selector>()
  function locator(selector: Selector): Locator {
    const node: Locator = {
      tap: () => driver.tap(selector),
      fill: (text) => driver.fill(selector, text),
      count: () => driver.count(selector),
      text: () => driver.text(selector),
    }
    selectors.set(node, selector)
    sources.set(node, { selector, clock: driver.clock, virtual: target === 'headless' })
    if ('role' in selector) {
      roleDiagnostics.set(node, async () => {
        const { role, name } = selector
        const requested = name === undefined ? role : `${role} ${JSON.stringify(name)}`
        const nearby = describeAccessibility(await driver.accessibility(), selector)
        return `getByRole requested ${requested}\nRendered accessibility roles and names: ${nearby.join(', ') || '(none)'}`
      })
    }
    return node
  }
  function interactions() {
    if (!driver.interactions)
      throw new Error(
        `The ${target} target has no touch gestures. Run one test with --target ios or android, or with --platform ios`,
      )
    return driver.interactions
  }
  function iosOnly(name: string) {
    return new Error(
      `The ${target} target does not support app.${name}(). Run one test with --target ios or --platform ios`,
    )
  }
  function pointResolver() {
    const rects = new Map<Locator, Promise<TestRect>>()
    return async (point: TestPoint) => {
      let { x, y } = point
      if ('locator' in point) {
        const selector = selectors.get(point.locator)
        if (!selector) throw new Error('Use a locator from this test app')
        let pending = rects.get(point.locator)
        if (!pending) {
          pending = Promise.resolve(interactions().bounds(selector))
          rects.set(point.locator, pending)
        }
        const bounds = await pending
        if (!(bounds.width > 0 && bounds.height > 0))
          throw new Error('The target has no bounds')
        x = bounds.x + (x ?? bounds.width / 2)
        y = bounds.y + (y ?? bounds.height / 2)
      }
      if (
        x === undefined ||
        y === undefined ||
        !Number.isFinite(x) ||
        !Number.isFinite(y) ||
        x < 0 ||
        y < 0
      )
        throw new RangeError('Use finite, nonnegative viewport coordinates')
      return { x, y }
    }
  }
  async function slide(from: TestPoint, to: TestPoint, durationMs: number) {
    const input = interactions()
    validateDuration(durationMs)
    const resolve = pointResolver()
    const [start, end] = await Promise.all([resolve(from), resolve(to)])
    const intervals = Math.min(1200, Math.max(2, Math.ceil(durationMs / (1000 / 60))))
    const samples: TouchSample[] = [{ pointerId: 1, phase: 'down', atMs: 0, ...start }]
    for (let i = 1; i <= intervals; i++) {
      const fraction = i / intervals
      samples.push({
        pointerId: 1,
        phase: 'move',
        atMs: durationMs * fraction,
        x: start.x + (end.x - start.x) * fraction,
        y: start.y + (end.y - start.y) * fraction,
      })
    }
    samples.push({ pointerId: 1, phase: 'up', atMs: durationMs, ...end })
    await input.touch(samples)
  }
  return {
    clock: driver.clock,
    async screenshot(name) {
      if (!driver.screenshot)
        throw new Error(
          `The ${target} target has no screen to capture. Run one test with --target web, ios, android, macos, linux or windows`,
        )
      const file = await capture(name + '.png')
      await driver.screenshot(file)
      return file
    },
    async record(name, run) {
      if (!driver.record)
        throw new Error(
          `The ${target} target cannot record. Run one test with --target ios or android`,
        )
      const file = await capture(name + '.mp4')
      const stop = await driver.record(file)
      try {
        await run()
      } catch (error) {
        // the test's own failure matters more than a recording that did not finish
        await stop().catch(() => {})
        throw error
      }
      await stop()
      return file
    },
    getByTestId: (testId) => locator({ testId }),
    getByRole: (role: string, { name }: { name?: string } = {}) =>
      locator({ role, name }),
    getByText: (text) => locator({ text }),
    async touch(steps) {
      const input = interactions()
      validateTouch(steps)
      const resolve = pointResolver()
      const samples = await Promise.all(
        steps.map(async ({ point, phase, atMs }) => ({
          pointerId: 1,
          phase,
          atMs,
          ...(await resolve(point)),
        })),
      )
      await input.touch(samples)
    },
    drag: (from, to, { durationMs = 300 } = {}) => slide(from, to, durationMs),
    swipe: (from, to, { durationMs = 150 } = {}) => slide(from, to, durationMs),
    async longPress(point, { durationMs = 600 } = {}) {
      const input = interactions()
      validateDuration(durationMs)
      const location = await pointResolver()(point)
      await input.touch([
        { pointerId: 1, phase: 'down', atMs: 0, ...location },
        { pointerId: 1, phase: 'up', atMs: durationMs, ...location },
      ])
    },
    async doubleTap(point, { intervalMs = 100 } = {}) {
      const input = interactions()
      validateDuration(intervalMs)
      const location = await pointResolver()(point)
      await input.touch([
        { pointerId: 1, phase: 'down', atMs: 0, ...location },
        { pointerId: 1, phase: 'up', atMs: 32, ...location },
        { pointerId: 1, phase: 'down', atMs: 32 + intervalMs, ...location },
        { pointerId: 1, phase: 'up', atMs: 64 + intervalMs, ...location },
      ])
    },
    async native(testId) {
      if (!driver.interactions?.native) throw iosOnly('native')
      return driver.interactions.native(testId)
    },
    async events() {
      if (!driver.interactions?.events) throw iosOnly('events')
      return driver.interactions.events()
    },
  }
}

function validateDuration(durationMs: number) {
  if (!Number.isFinite(durationMs) || durationMs < 0)
    throw new RangeError('Use finite, nonnegative touch times')
}

function validateTouch(steps: readonly TouchStep[]) {
  if (
    steps.length < 2 ||
    steps[0].phase !== 'down' ||
    steps[0].atMs !== 0 ||
    !['up', 'cancel'].includes(steps[steps.length - 1].phase)
  )
    throw new Error(
      'A touch sequence starts with down at 0 ms and ends with up or cancel',
    )
  let previous = 0
  for (const [index, step] of steps.entries()) {
    validateDuration(step.atMs)
    if (step.atMs < previous) throw new RangeError('Touch times must be in order')
    if (index > 0 && index < steps.length - 1 && step.phase !== 'move')
      throw new Error(
        'Only move is allowed between the start and end of a touch sequence',
      )
    previous = step.atMs
  }
}
function isLocator(value: unknown): value is Locator {
  return (
    typeof value === 'object' &&
    value !== null &&
    'count' in value &&
    typeof value.count === 'function' &&
    'text' in value &&
    typeof value.text === 'function'
  )
}

function explain(error: Error, note: string) {
  const stack = error.stack
  error.message += '\n' + note
  if (stack) error.stack = stack + '\n' + note
}

// headless time is virtual, so a wait costs the same frames on every run. elsewhere the reads count too
async function within(
  locator: Locator,
  timeoutMs: number,
  assertion: (locator: Locator) => Promise<void>,
) {
  if (!Number.isFinite(timeoutMs) || timeoutMs < 0)
    throw new RangeError('Use a finite, nonnegative timeoutMs')
  const source = sources.get(locator)
  if (!source) throw new Error('Use a locator from this test app')
  const { selector, clock, virtual } = source
  const start = performance.now()
  let waited = 0
  for (;;) {
    try {
      return await assertion(locator)
    } catch (error) {
      if (!virtual) waited = performance.now() - start
      if (waited >= timeoutMs) {
        if (error instanceof Error) {
          const last =
            error instanceof AssertionError
              ? `, last found ${JSON.stringify(error.actual)}`
              : ''
          explain(error, `Waited ${timeoutMs} ms for ${JSON.stringify(selector)}${last}`)
        }
        throw error
      }
    }
    const step = Math.min(virtual ? 1000 / 60 : 50, timeoutMs - waited)
    await clock.advance(step)
    waited += step
  }
}

export function expect(actual: unknown): Expectation {
  async function assertLocator(
    assertion: (locator: Locator) => Promise<void>,
    { timeoutMs = 0 }: { timeoutMs?: number } = {},
  ) {
    if (!isLocator(actual)) throw new TypeError('Expected a One test locator')
    try {
      await (timeoutMs === 0 ? assertion(actual) : within(actual, timeoutMs, assertion))
    } catch (error) {
      if (error instanceof Error) {
        const diagnostic = await roleDiagnostics
          .get(actual)?.()
          .catch(() => undefined)
        if (diagnostic) explain(error, diagnostic)
      }
      throw error
    }
  }
  return {
    toBe: (expected: unknown) => strictEqual(actual, expected),
    toEqual: (expected: unknown) => deepStrictEqual(actual, expected),
    toExist: (options) =>
      assertLocator(async (locator) => {
        strictEqual(await locator.count(), 1, 'Expected exactly one matching element')
      }, options),
    toHaveCount: (expected, options) =>
      assertLocator(async (locator) => {
        strictEqual(await locator.count(), expected)
      }, options),
    toHaveText: (expected, options) =>
      assertLocator(async (locator) => {
        strictEqual(await locator.text(), expected)
      }, options),
  }
}
