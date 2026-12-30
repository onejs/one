import { mkdtemp } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { setTimeout as sleep } from 'node:timers/promises'
import { buildApp } from '@one/bundler/build-app'
import { removeRetrying } from '@one/bundler/host-files'
import { framePerformance } from '../../one-v3/src/testing/performance'
import { serveProduction } from './productionServe'
import { settleTimeout } from './testNative/transport'
import { launchWebBrowser, resolveWebBrowser, waitFor } from './testWebBrowser'
import type { Driver, OpenOptions, Selector } from '../../one-v3/src/testing/types'
import type { WebSession } from './testWebBrowser'

type AXNode = {
  ignored: boolean
  role?: { value: unknown }
  name?: { value: unknown }
  nodeId: string
  parentId?: string
  backendDOMNodeId?: number
}

type Evaluation<Value> = {
  result: { value: Value; objectId?: string; description?: string }
  exceptionDetails?: { text: string; exception?: { description?: string } }
}

function evaluated<Value>(evaluation: Evaluation<Value>) {
  const error = evaluation.exceptionDetails
  if (error) throw new Error(error.exception?.description?.split('\n')[0] ?? error.text)
  return evaluation.result
}

const literal = (value: unknown) => JSON.stringify(value) ?? 'undefined'

function pageControls(cdp: WebSession) {
  return {
    async evaluate<Value, Args extends unknown[]>(
      script: (...args: Args) => Value | Promise<Value>,
      ...args: Args
    ) {
      const result = await cdp.send<Evaluation<Value>>('Runtime.evaluate', {
        expression: `(${script})(${args.map(literal).join(',')})`,
        returnByValue: true,
        awaitPromise: true,
      })
      return evaluated(result).value
    },
    mouse: {
      move: (x: number, y: number) =>
        cdp.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x, y }),
      wheel: (x: number, y: number, deltaY: number) =>
        cdp.send('Input.dispatchMouseEvent', {
          type: 'mouseWheel',
          x,
          y,
          deltaX: 0,
          deltaY,
        }),
    },
  }
}

type Page = ReturnType<typeof pageControls>

// chromium drops what a script was doing when another document replaces its page. run only waits
// or reads, so it starts again there. a closed tab fails the next try with an error of its own
async function acrossDocuments<Value>(run: () => Promise<Value>) {
  const deadline = performance.now() + 30_000
  while (true) {
    try {
      return await run()
    } catch (error) {
      if (
        !(error instanceof Error) ||
        !/navigated or closed|context was destroyed|Cannot find (default execution )?context|Could not find object|No node with given id/.test(
          error.message,
        ) ||
        performance.now() >= deadline
      )
        throw error
      await sleep(25)
    }
  }
}

// resolves to what still moves or loads when the time is up, or to nothing once two frames in a row
// are at rest. animations that repeat forever are left out
export function whenPageSettled(page: Page, timeoutMs: number) {
  return page.evaluate(async (limit) => {
    const deadline = performance.now() + limit
    const changed = new Set<string>()
    // css animations have a timeline, while script animations write the element's inline style
    const changes = new MutationObserver((records) => {
      for (const { type } of records)
        changed.add(type === 'childList' ? 'new elements' : 'a style change')
    })
    changes.observe(document, {
      subtree: true,
      attributes: true,
      childList: true,
      attributeFilter: ['style', 'class'],
    })
    const scrolled = () => changed.add('a scroll')
    document.addEventListener('scroll', scrolled, true)
    const left = () => {
      const waiting = new Set(changed)
      changed.clear()
      if (document.fonts.status === 'loading') waiting.add('fonts')
      for (const animation of document.getAnimations())
        if (
          (animation.playState === 'running' || animation.pending) &&
          animation.timeline instanceof DocumentTimeline &&
          Number.isFinite(animation.effect?.getComputedTiming().endTime)
        )
          waiting.add(
            animation instanceof CSSTransition ? 'a transition' : 'an animation',
          )
      for (const image of document.images) {
        if (image.complete) continue
        const box = image.getClientRects()[0]
        if (
          box &&
          box.bottom > 0 &&
          box.right > 0 &&
          box.top < innerHeight &&
          box.left < innerWidth
        )
          waiting.add(`the image ${(image.currentSrc || image.src).slice(0, 200)}`)
      }
      return [...waiting].join(', ')
    }
    try {
      let quiet = 0
      let last = ''
      while (quiet < 2) {
        await new Promise(requestAnimationFrame)
        const current = left()
        quiet = current ? 0 : quiet + 1
        if (current) last = current
        if (quiet < 2 && performance.now() >= deadline) return last
      }
      return ''
    } finally {
      changes.disconnect()
      document.removeEventListener('scroll', scrolled, true)
    }
  }, timeoutMs)
}

export function afterFrames(page: Page, count: number) {
  return page.evaluate(
    (frames) =>
      new Promise<void>((resolve) => {
        function next() {
          if (--frames) requestAnimationFrame(next)
          else resolve()
        }
        requestAnimationFrame(next)
      }),
    count,
  )
}

async function frameSampler(page: Page, cdp: WebSession) {
  await cdp.send('Performance.enable')
  await page.evaluate(() => {
    const times: number[] = []
    Reflect.set(window, '__oneTestFrameTimes', times)
    const frame = (time: number) => {
      if (times.length === 20_000) times.splice(0, 1000)
      times.push(time)
      requestAnimationFrame(frame)
    }
    requestAnimationFrame(frame)
  })
  const timestamps = () =>
    page.evaluate(() => {
      const value: unknown = Reflect.get(window, '__oneTestFrameTimes')
      if (
        !Array.isArray(value) ||
        !value.every((t): t is number => typeof t === 'number')
      )
        throw new Error('The page navigated away from its frame sampler')
      return value
    })
  const cpuTime = async () => {
    const { metrics } = await cdp.send<{ metrics: { name: string; value: number }[] }>(
      'Performance.getMetrics',
    )
    const cpu = metrics.find(({ name }) => name === 'TaskDuration')?.value
    if (cpu === undefined) throw new Error('Chromium did not report renderer CPU time')
    return cpu * 1000
  }
  await afterFrames(page, 8)
  const baseline = await timestamps()
  const intervals = baseline
    .slice(1)
    .map((time, i) => time - baseline[i])
    .sort((a, b) => a - b)
  const refreshMs = intervals[Math.floor(intervals.length / 2)]
  return async () => {
    const [startFrames, startCpu] = await Promise.all([timestamps(), cpuTime()])
    const since = startFrames.at(-1) ?? 0
    const start = performance.now()
    return async () => {
      await afterFrames(page, 2)
      const [times, endCpu] = await Promise.all([timestamps(), cpuTime()])
      const sampled = times.filter((time) => time >= since)
      return framePerformance(
        sampled.slice(1).map((time, i) => time - sampled[i]),
        refreshMs,
        endCpu - startCpu,
        performance.now() - start,
      )
    }
  }
}

function documentMatches(selector: Exclude<Selector, { role: string }>) {
  function elements(root: Document | ShadowRoot): Element[] {
    return [...root.querySelectorAll('*')].flatMap((node) =>
      node.shadowRoot ? [node, ...elements(node.shadowRoot)] : [node],
    )
  }
  const all = elements(document)
  if ('testId' in selector)
    return all.filter(
      (node) =>
        node.getAttribute('id') === selector.testId ||
        node.getAttribute('data-testid') === selector.testId,
    )
  const normalize = (text: string) => text.replace(/\s+/g, ' ').trim()
  const text = normalize(selector.text)
  const matches = all.filter((node) => {
    if (node.closest('head, script, style, noscript')) return false
    const value =
      node instanceof HTMLInputElement &&
      ['button', 'submit', 'reset'].includes(node.type)
        ? node.value
        : (node.textContent ?? '')
    return normalize(value) === text
  })
  const ancestors = new Set<Element>()
  for (const match of matches) {
    for (
      let parent = match.parentElement;
      parent && !ancestors.has(parent);
      parent = parent.parentElement
    )
      ancestors.add(parent)
  }
  return matches.filter((node) => !ancestors.has(node))
}

function webLocators(cdp: WebSession) {
  async function accessibilityTree() {
    const { nodes } = await cdp.send<{ nodes: AXNode[] }>('Accessibility.getFullAXTree')
    return nodes.filter((node) => !node.ignored)
  }
  async function roleMatches(selector: Extract<Selector, { role: string }>) {
    if (!/^[a-z][a-z0-9-]*$/.test(selector.role))
      throw new Error(`Invalid accessibility role ${selector.role}`)
    const nodes = await accessibilityTree()
    return nodes.filter(
      (node) =>
        node.backendDOMNodeId &&
        node.role?.value === selector.role &&
        (selector.name === undefined || (node.name?.value ?? '') === selector.name),
    )
  }
  async function find(selector: Selector) {
    if ('role' in selector) {
      const nodes = await roleMatches(selector)
      if (nodes.length > 1) throw new Error('The locator matched more than one element')
      if (!nodes.length) return
      const { object } = await cdp.send<{ object: { objectId?: string } }>(
        'DOM.resolveNode',
        {
          backendNodeId: nodes[0].backendDOMNodeId,
        },
      )
      return object.objectId
    }
    return (await select(selector, true)).objectId
  }
  async function select(selector: Exclude<Selector, { role: string }>, single: boolean) {
    const result = await cdp.send<Evaluation<number>>('Runtime.evaluate', {
      expression: `(() => {
        const matches = (${documentMatches})(${literal(selector)});
        if (!${single}) return matches.length;
        if (matches.length > 1) throw new Error('The locator matched more than one element');
        return matches[0];
      })()`,
      returnByValue: !single,
    })
    return evaluated(result)
  }
  return {
    async accessibility() {
      return (await accessibilityTree()).map((node) => ({
        role: String(node.role?.value ?? ''),
        name: String(node.name?.value ?? ''),
        id: node.nodeId,
        parentId: node.parentId,
      }))
    },
    count: (selector: Selector) =>
      acrossDocuments(async () =>
        'role' in selector
          ? (await roleMatches(selector)).length
          : (await select(selector, false)).value,
      ),
    async onElement<Value>(
      selector: Selector,
      action: (this: HTMLElement) => Value | Promise<Value>,
      timeout: string,
    ) {
      return waitFor(
        () =>
          acrossDocuments(async () => {
            const objectId = await find(selector)
            if (!objectId) return
            try {
              const result = await cdp.send<Evaluation<Value>>('Runtime.callFunctionOn', {
                objectId,
                functionDeclaration: action.toString(),
                returnByValue: true,
                awaitPromise: true,
              })
              const value = evaluated(result).value
              return value === null ? undefined : { value }
            } finally {
              await cdp.send('Runtime.releaseObject', { objectId })
            }
          }),
        5000,
        timeout,
      )
    },
  }
}

async function navigate(
  cdp: WebSession,
  target: URL,
  options: OpenOptions,
  errors: string[],
) {
  const loaded = new Set<string>()
  const statuses = new Map<string, number>()
  cdp.on<{ name: string; loaderId: string }>(
    'Page.lifecycleEvent',
    ({ name, loaderId }) => {
      if (name === 'load') loaded.add(loaderId)
    },
  )
  cdp.on<{ type: string; loaderId: string; response: { status: number } }>(
    'Network.responseReceived',
    ({ type, loaderId, response }) => {
      if (type === 'Document') statuses.set(loaderId, response.status)
    },
  )
  cdp.on<{ exceptionDetails: { text: string; exception?: { description?: string } } }>(
    'Runtime.exceptionThrown',
    ({ exceptionDetails }) =>
      errors.push(
        exceptionDetails.exception?.description?.split('\n')[0] ?? exceptionDetails.text,
      ),
  )
  cdp.on<{ type: string }>('Page.javascriptDialogOpening', ({ type }) => {
    const accept =
      type === 'confirm'
        ? Boolean(options.confirm)
        : type === 'prompt' && options.prompt != null
    void cdp
      .send('Page.handleJavaScriptDialog', {
        accept,
        promptText: accept && type === 'prompt' ? options.prompt : undefined,
      })
      .catch((error) => errors.push(String(error)))
  })
  await Promise.all([
    cdp.send('Page.enable'),
    cdp.send('Runtime.enable'),
    cdp.send('Network.enable'),
    cdp.send('Emulation.setDeviceMetricsOverride', {
      width: options.width ?? 390,
      height: options.height ?? 844,
      deviceScaleFactor: 1,
      mobile: false,
    }),
    cdp.send('Emulation.setEmulatedMedia', {
      features: [{ name: 'prefers-color-scheme', value: options.appearance ?? 'light' }],
    }),
  ])
  await cdp.send('Page.setLifecycleEventsEnabled', { enabled: true })
  if (options.storage || options.clipboard !== undefined) {
    const initialize = (
      origin: string,
      storage: OpenOptions['storage'],
      clipboard?: string,
    ) => {
      if (location.origin !== origin) return
      for (const [key, value] of Object.entries(storage ?? {}))
        localStorage.setItem(key, value)
      if (clipboard !== undefined) {
        let contents = clipboard
        Object.defineProperty(navigator, 'clipboard', {
          value: {
            readText: async () => contents,
            writeText: async (value: string) => {
              contents = value
            },
          },
        })
      }
    }
    await cdp.send('Page.addScriptToEvaluateOnNewDocument', {
      source: `(${initialize})(${literal(target.origin)},${literal(options.storage)},${literal(options.clipboard)})`,
    })
  }
  const mocks = new Map(
    Object.entries(options.fetch ?? {}).map(([path, response]) => [
      new URL(path, target.origin).href,
      response,
    ]),
  )
  if (mocks.size) {
    cdp.on<{
      requestId: string
      request: { url: string; method: string; headers: Record<string, string> }
    }>('Fetch.requestPaused', ({ requestId, request }) => {
      const response = mocks.get(request.url)
      const failed = (error: unknown) => errors.push(String(error))
      if (!response) {
        void cdp.send('Fetch.continueRequest', { requestId }).catch(failed)
        return
      }
      const headers = new Headers()
      const incoming = new Headers(request.headers)
      const method = incoming.get('access-control-request-method')
      const preflight = request.method === 'OPTIONS' && method
      if (new URL(request.url).origin !== target.origin) {
        headers.set('access-control-allow-origin', target.origin)
        headers.set('access-control-allow-credentials', 'true')
        if (preflight) {
          headers.set('access-control-allow-methods', method)
          headers.set(
            'access-control-allow-headers',
            incoming.get('access-control-request-headers') ?? '',
          )
        }
      }
      for (const [key, value] of Object.entries(response.headers ?? {}))
        headers.set(key, value)
      void cdp
        .send('Fetch.fulfillRequest', {
          requestId,
          responseCode: preflight ? 204 : (response.status ?? 200),
          body: Buffer.from(preflight ? '' : (response.body ?? '')).toString('base64'),
          responseHeaders: Array.from(headers, ([name, value]) => ({ name, value })),
        })
        .catch(failed)
    })
    await cdp.send('Fetch.enable', {
      patterns: [...mocks.keys()].map((url) => ({
        urlPattern: url.replace(/[\\?*]/g, '\\$&'),
      })),
    })
  }
  const { loaderId, errorText } = await cdp.send<{
    loaderId?: string
    errorText?: string
  }>('Page.navigate', { url: target.href })
  if (errorText || !loaderId)
    throw new Error(
      `Could not open ${target.pathname}${errorText ? `: ${errorText}` : ''}`,
    )
  await waitFor(
    () => loaded.has(loaderId),
    30_000,
    `Timed out loading ${target.pathname}`,
  )
  const status = statuses.get(loaderId)
  if (status === undefined || status < 200 || status >= 300)
    throw new Error(`The app returned HTTP ${status ?? 'unknown'} for ${target.pathname}`)
}

export async function buildTestWeb(root: string, keepComponentNames = false) {
  const outdir = await mkdtemp(join(tmpdir(), 'one-test-web-'))
  const close = () => removeRetrying(outdir, { recursive: true, force: true })
  try {
    const build = await buildApp({
      root,
      outdir,
      target: 'node',
      cacheKey: String(Date.now()),
      keepComponentNames,
    })
    const { manifest, routeMap } = build.builtServer
    return { outdir, close, manifest, routeMap }
  } catch (error) {
    await close()
    throw error
  }
}

export async function openWebSuite(executable: string, url: URL, fps: boolean) {
  const browser = await launchWebBrowser(executable)
  return {
    async open(options: OpenOptions) {
      const cdp = await browser.newPage()
      const page = pageControls(cdp)
      const errors: string[] = []
      try {
        await navigate(cdp, new URL(options.path ?? '/', url), options, errors)
        await acrossDocuments(() => afterFrames(page, 2))
        await waitFor(
          () =>
            acrossDocuments(() =>
              page.evaluate(() => !document.querySelector('[data-one-stage-mirror=""]')),
            ),
          30_000,
          'Timed out waiting for the Stage to render',
        )
        const startFrames = fps ? await frameSampler(page, cdp) : undefined
        const performance = await startFrames?.()
        const locator = webLocators(cdp)
        return {
          accessibility: locator.accessibility,
          page,
          cdp,
          errors,
          startFrames,
          clock: {
            advance(ms: number) {
              if (!Number.isFinite(ms) || ms < 0)
                throw new RangeError('Advance by finite, nonnegative milliseconds')
              return sleep(ms)
            },
            async settle({ timeoutMs = 5000 }: { timeoutMs?: number } = {}) {
              const deadline = Date.now() + timeoutMs
              const left = await acrossDocuments(() =>
                whenPageSettled(page, Math.max(0, deadline - Date.now())),
              )
              if (left) throw new Error(settleTimeout(timeoutMs, left))
            },
          },
          async screenshot(file: string) {
            const { data } = await cdp.send<{ data: string }>('Page.captureScreenshot', {
              format: 'png',
            })
            await Bun.write(file, Buffer.from(data, 'base64'))
          },
          async tap(selector: Selector) {
            const {
              value: { x, y },
            } = await locator.onElement(
              selector,
              async function () {
                if (this.closest(':disabled,[aria-disabled="true"]')) return null
                this.scrollIntoView({ block: 'nearest', inline: 'nearest' })
                const bounds = this.getClientRects()[0]
                if (!bounds) return null
                const left = Math.max(0, bounds.left)
                const top = Math.max(0, bounds.top)
                const right = Math.min(innerWidth, bounds.right)
                const bottom = Math.min(innerHeight, bounds.bottom)
                if (right <= left || bottom <= top) return null
                const x = (left + right) / 2
                const y = (top + bottom) / 2
                const root = this.getRootNode()
                const hit = (
                  root instanceof ShadowRoot ? root : document
                ).elementFromPoint(x, y)
                const mirror = this.closest('[data-one-stage-mirror]')
                const canvas = mirror?.parentElement?.querySelector('canvas')
                if (this.contains(hit)) return { x, y }
                if (!canvas || hit !== canvas) return null
                const detail: { x: number; y: number; result?: Promise<boolean> } = {
                  x,
                  y,
                }
                this.dispatchEvent(
                  new CustomEvent('one-stage-hit-test', { bubbles: true, detail }),
                )
                return (await detail.result) ? { x, y } : null
              },
              'Timed out waiting for a clickable element',
            )
            await page.mouse.move(x, y)
            const mouse = { x, y, button: 'left', clickCount: 1 }
            await cdp.send('Input.dispatchMouseEvent', {
              ...mouse,
              type: 'mousePressed',
              buttons: 1,
            })
            await cdp.send('Input.dispatchMouseEvent', {
              ...mouse,
              type: 'mouseReleased',
            })
            await acrossDocuments(() => afterFrames(page, 2))
          },
          async fill(selector: Selector, text: string) {
            await locator.onElement(
              selector,
              function () {
                if (
                  !this.getClientRects().length ||
                  this.closest(':disabled,[aria-disabled="true"]')
                )
                  return null
                if (
                  this instanceof HTMLInputElement ||
                  this instanceof HTMLTextAreaElement
                ) {
                  if (this.readOnly) return null
                  this.focus()
                  this.select()
                } else if (this.isContentEditable) {
                  this.focus()
                  const range = document.createRange()
                  range.selectNodeContents(this)
                  const selection = window.getSelection()
                  selection?.removeAllRanges()
                  selection?.addRange(range)
                } else {
                  throw new Error(
                    'Fill requires an input, textarea or contenteditable element',
                  )
                }
                return true
              },
              'Timed out waiting for an editable element',
            )
            if (text) await cdp.send('Input.insertText', { text })
            else {
              const key = {
                key: 'Backspace',
                code: 'Backspace',
                windowsVirtualKeyCode: 8,
              }
              await cdp.send('Input.dispatchKeyEvent', { ...key, type: 'rawKeyDown' })
              await cdp.send('Input.dispatchKeyEvent', { ...key, type: 'keyUp' })
            }
            await acrossDocuments(() => afterFrames(page, 2))
          },
          count: locator.count,
          text: async (selector: Selector) =>
            (
              await locator.onElement(
                selector,
                function () {
                  return (this.innerText ?? this.textContent ?? '').trim()
                },
                'Timed out waiting for text',
              )
            ).value,
          performance,
          close: cdp.close,
        } satisfies Driver & {
          page: Page
          cdp: WebSession
          errors: string[]
          startFrames?: typeof startFrames
        }
      } catch (error) {
        await cdp.close()
        throw error
      }
    },
    close: browser.close,
  }
}

export async function prepareWeb(root: string, fps: boolean, existingUrl?: string) {
  if (existingUrl) {
    const url = new URL(existingUrl)
    return openWebSuite(await resolveWebBrowser(), url, fps)
  }
  return serveTestWeb(await buildTestWeb(root), fps)
}

export async function serveTestWeb(
  build: Awaited<ReturnType<typeof buildTestWeb>>,
  fps: boolean,
) {
  let server: Awaited<ReturnType<typeof serveProduction>> | undefined
  const close = async () => {
    try {
      await server?.close()
    } finally {
      await build.close()
    }
  }
  try {
    server = await serveProduction(build.outdir, 0, '127.0.0.1')
    const suite = await openWebSuite(await resolveWebBrowser(), server.url, fps)
    return {
      ...suite,
      async close() {
        try {
          await suite.close()
        } finally {
          await close()
        }
      },
    }
  } catch (error) {
    await close()
    const step = server ? 'browser' : 'web server'
    throw new Error(
      `FAIL ${step} · ${error instanceof Error ? error.message : String(error)}`,
    )
  }
}
