import { join } from 'node:path'
import { setTimeout as sleep } from 'node:timers/promises'
import type {
  Driver,
  Interactions,
  OpenOptions,
  PerformanceResult,
  Selector,
  TestRect,
  TestTarget,
} from '../../../one-v3/src/testing/types'

export type TestNode = TestRect & {
  id?: string
  role: string
  name: string
  text: string
  // what the elements inside a container say, which getByText finds on those elements
  content?: string
}

export type NativeOptions = {
  device?: string
  app?: string
  bundleId?: string
  scheme?: string
  fps?: boolean
}

export type NativeApp = {
  snapshot(): Promise<TestNode[]>
  settle(timeoutMs?: number): Promise<void>
  interactions?: Omit<Interactions, 'bounds'>
  viewportBounds?(node: TestNode): Promise<TestRect>
  tap(node: TestNode): Promise<void>
  fill(node: TestNode, text: string): Promise<void>
  performance?(): Promise<PerformanceResult>
  screenshot: NonNullable<Driver['screenshot']>
  record?: Driver['record']
  close(): Promise<void>
}

export type NativeTarget = Exclude<TestTarget, 'headless' | 'web'>

export function desktopLog(root: string) {
  const stdout = Bun.file(join(root, 'app.stdout'))
  const stderr = Bun.file(join(root, 'app.stderr'))
  return {
    streams: { stdout, stderr },
    async failure(cause: unknown) {
      const message = cause instanceof Error ? cause.message : String(cause)
      const output = await Promise.all(
        [stdout, stderr].map((file) => file.text().catch(() => '')),
      )
      return new Error(
        [message, ...output.map((s) => s.trim())].filter(Boolean).join('\n'),
        { cause },
      )
    },
  }
}

export async function command(
  tool: string,
  args: string[],
  stdin?: string,
  env?: NodeJS.ProcessEnv,
  timeoutMs = 30_000,
): Promise<string> {
  const proc = Bun.spawn([tool, ...args], {
    stdin: stdin === undefined ? 'ignore' : new Blob([stdin]),
    stdout: 'pipe',
    stderr: 'pipe',
    env,
    signal: AbortSignal.timeout(timeoutMs),
    windowsHide: true,
  })
  const [code, output, errors] = await Promise.all([
    proc.exited,
    new Response(proc.stdout).text(),
    new Response(proc.stderr).text(),
  ])
  if (code !== 0)
    throw new Error(
      `${tool} ${args[0] ?? ''} failed (${code}): ${errors.trim() || output.trim()}`,
    )
  return output.trim()
}

export function record(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

export function isTestNode(value: unknown): value is TestNode {
  return (
    record(value) &&
    (value.id === undefined || typeof value.id === 'string') &&
    typeof value.role === 'string' &&
    typeof value.name === 'string' &&
    typeof value.text === 'string' &&
    (value.content === undefined || typeof value.content === 'string') &&
    [value.x, value.y, value.width, value.height].every(
      (n) => typeof n === 'number' && Number.isFinite(n),
    )
  )
}

export function string(value: unknown): string {
  return typeof value === 'string' ? value : ''
}

// a script that answers the test's requests in the app and sends the others to the network
export function fetchStubScript(stubs: NonNullable<OpenOptions['fetch']>) {
  const answers = Object.fromEntries(
    Object.entries(stubs).map(([key, answer]) => [
      URL.canParse(key) ? new URL(key).href : key,
      answer,
    ]),
  )
  return `{
  const answers = ${JSON.stringify(answers)}, network = globalThis.fetch
  globalThis.fetch = Object.assign(async (input, init) => {
    const href = input instanceof Request ? input.url : String(input)
    const url = URL.canParse(href) && new URL(href)
    const answer = url && (answers[url.href] ?? answers[url.pathname + url.search])
    if (!answer) return network(input, init)
    const signal = init?.signal ?? (input instanceof Request ? input.signal : undefined)
    signal?.throwIfAborted()
    return new Response(answer.body, answer)
  }, network)
}`
}

export function validateNativeOpen(options: OpenOptions, target: NativeTarget) {
  if (
    options.width !== undefined ||
    options.height !== undefined ||
    options.storage ||
    (options.fetch && target !== 'ios' && target !== 'android') ||
    options.clipboard !== undefined ||
    options.confirm !== undefined ||
    options.prompt !== undefined
  )
    throw new Error('Viewport overrides and host stubs require headless or web')
}

export async function waitForWindow(snapshot: () => Promise<TestNode[]>, name: string) {
  const deadline = performance.now() + 5000
  do {
    if ((await snapshot()).some((node) => node.width > 0 && node.height > 0)) return
    await sleep(50)
  } while (performance.now() < deadline)
  throw new Error(`No accessible window appeared for ${name}`)
}

// waits for two answers in a row that nothing moves or loads
export async function whenSettled(unsettled: () => Promise<string>, timeoutMs = 5000) {
  const deadline = performance.now() + timeoutMs
  let quiet = 0
  let left = ''
  while (quiet < 2) {
    const current = await unsettled()
    quiet = current ? 0 : quiet + 1
    if (current) left = current
    if (quiet < 2 && performance.now() >= deadline)
      throw new Error(settleTimeout(timeoutMs, left))
    await sleep(16)
  }
}

export const settleTimeout = (timeoutMs: number, left: string) =>
  `The app did not settle within ${timeoutMs} ms${left ? `, waiting for ${left}` : ''}`

export function nativeDriver(app: NativeApp): Driver {
  async function matches(selector: Selector) {
    return (await app.snapshot()).filter((node) => {
      if ('testId' in selector) return node.id === selector.testId
      if ('text' in selector) return node.text === selector.text
      return (
        node.role === selector.role &&
        (selector.name === undefined || node.name === selector.name)
      )
    })
  }
  async function element(selector: Selector) {
    const nodes = await matches(selector)
    if (nodes.length !== 1)
      throw new Error(
        `Expected one element for ${JSON.stringify(selector)}, found ${nodes.length}`,
      )
    return nodes[0]
  }
  return {
    accessibility: () => app.snapshot(),
    screenshot: app.screenshot,
    record: app.record,
    interactions: app.interactions && {
      ...app.interactions,
      async bounds(selector) {
        const node = await element(selector)
        return app.viewportBounds ? app.viewportBounds(node) : node
      },
    },
    clock: {
      async advance(ms) {
        if (!Number.isFinite(ms) || ms < 0)
          throw new RangeError('Advance by finite, nonnegative milliseconds')
        await sleep(ms)
      },
      settle: (options) => app.settle(options?.timeoutMs),
    },
    async tap(selector) {
      const node = await element(selector)
      if (!(node.width > 0 && node.height > 0))
        throw new Error('The target has no bounds')
      await app.tap(node)
    },
    async fill(selector, text) {
      await app.fill(await element(selector), text)
    },
    async count(selector) {
      return (await matches(selector)).length
    },
    async text(selector) {
      const { text, content } = await element(selector)
      return text || content || ''
    },
    performance: app.performance,
    close: app.close,
  }
}

export async function cpuTimeMs(pid: number) {
  const time = await command('/bin/ps', ['-p', String(pid), '-o', 'time='])
  const match = /^(?:(\d+)-)?(\d+:)*(\d+):(\d+(?:\.\d+)?)$/.exec(time)
  if (!match) throw new Error(`Cannot read CPU time for process ${pid}`)
  const days = Number(match[1] ?? 0) * 86_400
  const seconds = time
    .split('-')
    .at(-1)!
    .split(':')
    .reduce((total, part) => total * 60 + Number(part), 0)
  return (days + seconds) * 1000
}

export function appleRole(role: string) {
  switch (role.replace(/^AX/, '').toLowerCase()) {
    case 'statictext':
      return 'text'
    case 'textfield':
    case 'securetextfield':
    case 'textarea':
    case 'textview':
      return 'textbox'
    case 'radiobutton':
      return 'radio'
    case 'popupbutton':
    case 'combobox':
      return 'combobox'
    case 'image':
      return 'img'
    default:
      return role.replace(/^AX/, '').toLowerCase()
  }
}
