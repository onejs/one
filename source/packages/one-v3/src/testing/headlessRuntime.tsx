import { styleField, enumMembers } from '@one/runtime/core/style/schema'
import { wasmRuntime } from '@one/runtime/core/web/wasm-runtime'
import { sampleValuesOnFrames } from '@one/runtime/value/client'
import { readStyleRecord } from '@one/runtime/web/client'
import { CommitOp } from '@one/runtime/web/commit'
import { COMMIT_WORDS, Personality, PointerPhase } from '@one/runtime/web/coreContract'
import { installDOMGlobals } from '@one/runtime/web/dom-window'
import {
  createRoot,
  flushDOMUpdates,
  onReactRenderError,
  PeachInstance,
} from '@one/runtime/web/react-client'
import { createWasmCore } from '@one/runtime/web/standalone-wasm-link'
import { textEditTypes } from '@one/runtime/web/text-contract'
import { closurePainter, type Painter } from '@one/runtime/web/wasm-core'
import { attachWasmFocus, attachWasmHtml } from '@one/runtime/web/wasm-html'
import type { virtualClock } from './clock'
import type {
  Driver,
  Interactions,
  ListRowPresentation,
  NativeState,
  OpenOptions,
  Selector,
  TraceCommit,
} from './types'
import type {
  PeachCore,
  PeachDevice,
  PeachNode,
  PeachSurface,
  StorageHost,
} from '@one/runtime/web/coreContract'
import type { ReactNode } from 'react'

export type HeadlessHost = {
  wasm: WebAssembly.Module
  font: Uint8Array
  scale?: number
  loadImage?: Painter['loadImage']
  options: OpenOptions
  clock: ReturnType<typeof virtualClock>
  storage: StorageHost
  wallNow: () => number
  trace?: (entry: TraceCommit) => void
}

export type HeadlessMount = {
  core: Awaited<ReturnType<typeof createWasmCore<ReturnType<typeof closurePainter>>>> &
    Pick<ReturnType<typeof attachWasmLists>, 'listItemFrame'>
  surface: PeachSurface
  root: ReturnType<typeof createRoot>
  onClose(cleanup: () => void): void
}

function attachWasmLists<T extends PeachCore>(host: T) {
  const { core, scratch, view, int, ok } = wasmRuntime(host)
  return Object.assign(host, {
    listPlan(node: PeachNode, sequence: number) {
      if (!int('peach_list_plan_read', core, BigInt(node), sequence, scratch)) return null
      const v = view()
      const indices = (offset: number) =>
        Array.from(
          new Uint32Array(
            v.buffer,
            v.getUint32(scratch + offset, true),
            v.getUint32(scratch + offset + 4, true),
          ),
        )
      return {
        urgent: v.getUint32(scratch + 4, true) ? indices(0) : undefined,
        rows: v.getUint8(scratch + 24) ? indices(8) : undefined,
        prefetch: v.getUint32(scratch + 20, true) ? indices(16) : undefined,
      }
    },
    // a peach_list_item_record: the row frame, its row node, then the measured flag.
    listItemFrame(list: PeachNode, index: number) {
      if (int('peach_list_item_read', core, BigInt(list), index >>> 0, scratch) !== 0)
        return { x: 0, y: 0, width: 0, height: 0, measured: false }
      const v = view()
      return {
        x: v.getFloat64(scratch, true),
        y: v.getFloat64(scratch + 8, true),
        width: v.getFloat64(scratch + 16, true),
        height: v.getFloat64(scratch + 24, true),
        measured: v.getUint32(scratch + 40, true) !== 0,
      }
    },
    listRowPresentation(row: PeachNode): ListRowPresentation {
      ok('peach_list_row_presentation', core, BigInt(row), scratch)
      const v = view()
      return {
        offset: v.getFloat64(scratch, true),
        opacity: v.getFloat64(scratch + 8, true),
        clip: v.getFloat64(scratch + 16, true),
        horizontal: v.getUint32(scratch + 24, true) !== 0,
        clipping: v.getUint32(scratch + 28, true) !== 0,
      }
    },
  })
}

export async function mountHeadless(
  host: HeadlessHost,
  render: (mount: HeadlessMount) => Promise<ReactNode>,
  device: PeachDevice = {
    width: host.options.width ?? 390,
    height: host.options.height ?? 844,
    dark: host.options.appearance === 'dark',
    scale: host.scale ?? 1,
    personality: Personality.none,
    safeLeft: 0,
    cornerRadii: [0, 0, 0, 0],
    safeRight: 0,
    safeTop: 0,
    safeBottom: 0,
  },
  observation?: {
    snapshot(): Omit<NativeState, 'element'>
    events: Interactions['events']
  },
): Promise<Driver> {
  const { clock, trace } = host
  let renderError: { cause: unknown } | undefined
  const recordRenderError = (cause: unknown) => {
    renderError ??= { cause }
  }
  const checkRenderError = () => {
    if (renderError) throw renderError.cause
  }
  const advance = async (ms: number) => {
    await clock.advance(ms)
    checkRenderError()
  }
  const core = attachWasmLists(
    attachWasmFocus(
      attachWasmHtml(
        await createWasmCore(host.wasm, (abi) => ({
          ...closurePainter(abi),
          loadImage: host.loadImage,
        })),
      ),
    ),
  )
  await core.font(host.font)
  const surface = core.createSurface(device)
  if (trace) {
    const apply = core.applyCommit
    const names = new Map(Object.entries(CommitOp).map(([name, op]) => [op, name]))
    core.applyCommit = (...args) => {
      const start = host.wallNow()
      const result = apply(...args)
      const commitMs = host.wallNow() - start
      const [, commands] = args
      const operations = []
      for (let i = 0; i < commands.length; i += COMMIT_WORDS)
        operations.push(`${names.get(commands[i]) ?? commands[i]} ${commands[i + 1]}`)
      trace({ atMs: clock.now(), commitMs, operations })
      return result
    }
  }
  if (!core.mediaMatch)
    throw new Error('The headless runtime must support native media queries')
  const styleViewport = () => device
  core.styleViewport = styleViewport
  installDOMGlobals({
    mediaMatch: core.mediaMatch,
    styleViewport,
    observeStyleViewport: () => () => {},
    localStorage: host.storage,
  })
  const root = createRoot(core, surface)
  const unsubscribeRenderError = onReactRenderError(recordRenderError)
  let sampleValues: (() => void) | undefined
  if (device.personality === Personality.ios)
    sampleValuesOnFrames((sample) => {
      sampleValues = sample
      return 0
    })
  let frameRequested = true
  core.onFrameRequest(() => {
    frameRequested = true
  })
  const tick = (time: number) => {
    frameRequested = false
    core.advance(surface, time)
    const events = core.drainEvents()
    if (host.loadImage && events.length) flushDOMUpdates(() => root.dispatch(events))
    else root.dispatch(events)
    const sample = sampleValues
    sampleValues = undefined
    sample?.()
  }
  clock.frames(tick, () =>
    frameRequested ? clock.now() : core.nextFrame(surface, clock.now()),
  )

  const cleanup: (() => void)[] = []
  const close = async () => {
    unsubscribeRenderError()
    for (const dispose of cleanup) dispose()
    root.unmount()
    await clock.advance(0)
    core.onFrameRequest(null)
    core.destroySurface(surface)
    core.destroy()
  }
  try {
    const app = await render({
      core,
      surface,
      root,
      onClose: (dispose) => cleanup.push(dispose),
    })
    root.render(app)
    await advance(1000 / 60)
  } catch (error) {
    await close()
    throw error
  }

  function renderedText(node: PeachInstance): string {
    if (node.nodeType !== 3) return node.mounted.map(renderedText).join('')
    const text = node.textContent
    const style = core.computedStyle?.(node.node)
    if (!style) return text
    const transform = readStyleRecord(style).find(
      (entry) => entry.field === styleField('textTransform'),
    )
    switch (transform && enumMembers('textTransform')[transform.value[0]]) {
      case 'uppercase':
        return text.toUpperCase()
      case 'lowercase':
        return text.toLowerCase()
      case 'capitalize':
        return text.replace(/(^|\s)\p{L}/gu, (letter) => letter.toUpperCase())
      default:
        return text
    }
  }

  function accessibleNodes() {
    return root.accessibility().map(({ node, accessibility, details }) => {
      const instance = root.getNode(node)
      const name = details?.name ?? ''
      const fromText =
        instance &&
        name &&
        !accessibility?.label &&
        !accessibility?.labelledBy?.length &&
        instance.textContent.trim() === name
      return {
        instance,
        accessibility,
        name: fromText ? renderedText(instance).trim() : name,
      }
    })
  }

  function matches(selector: Selector) {
    checkRenderError()
    if (!('text' in selector))
      return accessibleNodes().flatMap(({ instance, accessibility, name }) => {
        const selected =
          'testId' in selector
            ? accessibility?.identifier === selector.testId
            : accessibility?.semanticRole ===
                (selector.role === 'img' ? 'image' : selector.role) &&
              (selector.name === undefined || name === selector.name)
        if (!selected) return []
        return instance ? [instance] : []
      })
    const normalize = (text: string) => text.replace(/\s+/g, ' ').trim()
    const text = normalize(selector.text)
    const found: PeachInstance[] = []
    function visit(node: PeachInstance) {
      if (['HEAD', 'SCRIPT', 'STYLE', 'NOSCRIPT'].includes(node.tagName)) return
      const before = found.length
      for (const child of node.mounted) if (child.nodeType !== 3) visit(child)
      if (found.length === before && normalize(node.textContent) === text)
        found.push(node)
    }
    for (const { node } of root.snapshot().children) {
      const instance = root.getNode(node)
      if (instance) visit(instance)
    }
    return found
  }
  function element(selector: Selector) {
    const nodes = matches(selector)
    if (nodes.length !== 1)
      throw new Error(
        `Expected one element for ${JSON.stringify(selector)}, found ${nodes.length}`,
      )
    return nodes[0]
  }
  return {
    accessibility() {
      return accessibleNodes().flatMap(({ accessibility, name }) => {
        const role = accessibility?.semanticRole
        return role ? [{ role: role === 'image' ? 'img' : role, name }] : []
      })
    },
    clock: {
      advance,
      async settle(options) {
        await clock.settle(options)
        checkRenderError()
      },
    },
    interactions: observation && {
      bounds: (selector) => core.nodeBoundingClientRect(element(selector).node),
      listRowPresentation(selector) {
        for (
          let node: PeachInstance['parent'] = element(selector);
          node instanceof PeachInstance;
          node = node.parent
        ) {
          if (node.props.listIndex !== undefined)
            return core.listRowPresentation(node.node)
        }
        throw new Error(`No list row contains ${JSON.stringify(selector)}`)
      },
      async touch(samples) {
        let previous = 0
        for (const { phase, pointerId, x, y, atMs } of samples) {
          await advance(atMs - previous)
          core.pointer(surface, PointerPhase[phase], pointerId, x, y, clock.now())
          tick(clock.now())
          await advance(0)
          previous = atMs
        }
      },
      async native(testId) {
        const nodes = testId === undefined ? [] : matches({ testId })
        if (nodes.length > 1)
          throw new Error(`More than one native view has test ID ${testId}`)
        const target = nodes[0]
        let details: NativeState['element'] = null
        if (target) {
          const geometry = core.nodeGeometry(target.node)
          const scrolls =
            target.dom?.tag === 'textarea' ||
            geometry.scrollWidth > geometry.clientWidth ||
            geometry.scrollHeight > geometry.clientHeight
          details = {
            focused: root.activeElement === target,
            selection: null,
            scrollOffset: scrolls
              ? { x: geometry.scrollLeft, y: geometry.scrollTop }
              : null,
          }
        }
        return { ...observation.snapshot(), element: details }
      },
      events: observation.events,
    },
    async tap(selector) {
      const target = element(selector)
      target.scrollIntoView({ block: 'nearest', inline: 'nearest' })
      const { x, y, width, height } = core.nodeBoundingClientRect(target.node)
      if (width <= 0 || height <= 0) throw new Error('The target has no bounds')
      const px = x + width / 2
      const py = y + height / 2
      core.pointer(surface, PointerPhase.down, 1, px, py, clock.now())
      core.pointer(surface, PointerPhase.up, 1, px, py, clock.now())
      tick(clock.now())
      await advance(0)
    },
    async fill(selector, text) {
      const target = element(selector)
      target.focus()
      core.domTextDidEdit(
        target.node,
        text,
        text.length,
        text.length,
        textEditTypes.indexOf('insertText'),
        text,
      )
      tick(clock.now())
      await advance(0)
    },
    async count(selector) {
      return matches(selector).length
    },
    async text(selector) {
      return element(selector).textContent.trim()
    },
    close,
  }
}
