import { writeDeviceRecord } from '../core/web/device-record'
import { EVENT_BYTES, EVENT_CAP, readEvents } from '../core/web/event-record'
import { readHandle } from '../core/web/handle'
import {
  SCROLL_BYTES,
  motionRecord,
  paragraphRecord,
  pointerId,
  pointerRecord,
  recognizerRecord,
  scrollRecord,
} from '../core/web/input-record'
import { listRecord } from '../core/web/list-record'
import {
  NESTED_EVENT_BYTES,
  NESTED_RESULT_BYTES,
  nestedEvent,
  nestedReply,
  nestedRequest,
  nestedResult,
} from '../core/web/nested-scroll'
import { clearSurfaceTables } from '../core/web/surface-tables'
import {
  registerWasmRuntime,
  type WasmAbi,
  type WasmHtmlImports,
} from '../core/web/wasm-runtime'
import { dispatchNativeNodeEvents } from '../native/event-handlers'
import { valueBackends } from '../value/transport-shared'
import {
  DEFAULT_PARAGRAPH,
  PeachError,
  statusOf,
  PeachStatus,
  STYLE_ENTRY_BYTES,
  resourceInfo,
  type NodeKind,
  type PeachCore,
  type PeachDevice,
  type PeachEvent,
  type PeachNode,
  type PeachRect,
  type PeachResource,
  type PeachSurface,
  type PeachTxn,
  type HoverPhase,
  type PointerPhase,
  type RecognizerDesc,
  type ParagraphProps,
  type ScrollProps,
  type NestedScrollHandler,
} from './coreContract'
import { decodeNativeText } from './wasm-memory'
import type { GesturePointer } from '../../../one-v3/src/platform/gesture/gestureContract'

export type { WasmAbi } from '../core/web/wasm-runtime'

// PeachCore over a wasm32 core that exports peach_core.h: each call copies its
// arguments into the module's memory and turns a failing status into
// PeachError. the browser fetches and decodes images (web/peach_core_web.h).
// the link's painter extension supplies the font, takes each decoded image and
// decides how frames reach the page: closure-v1 (the closure core's `abi`
// build) rasters with Skia, light-v1 (the `light` build, light-core.ts) hands
// the browser a display list.

export type Painter = Pick<PeachCore, 'font'> & {
  // a resource's decoded pixels, which the painter reports with peach_web_resource
  image(resource: PeachResource, bitmap: ImageBitmap, url: string): void | Promise<void>
  imageBytes?(resource: PeachResource, bytes: Uint8Array): void | Promise<void>
  loadImage?(resource: PeachResource, url: string): Promise<void> | undefined
  // how to decode a url's picture when it is drawn smaller than its file
  decodeOptions?(url: string): ImageBitmapOptions | undefined
}

export type FetchImageBlob = (url: string) => Promise<Blob>

type WasmHost = Pick<Required<PeachCore>, 'animateScroll'> & {
  pendingImageCount(): number
  applyCommit: NonNullable<PeachCore['applyCommit']>
  onFrameRequest(listener: (() => void) | null): void
  nextFrame(surface: PeachSurface, timeMs: number): number
  // peach_mount_frame: input, values and resources advance without painting
  advance(surface: PeachSurface, timeMs: number): void
  // peach_input_wheel: whether the core scrolled or holds the wheel for an answer
  wheel(
    surface: PeachSurface,
    x: number,
    y: number,
    dx: number,
    dy: number,
    timeMs: number,
  ): boolean
  negotiateResponder(
    target: number,
    phase: number,
    invoke: (node: number, action: number, phase: number) => number,
  ): number
  currentResponder(): number
  clearResponder(): void
}

const fetchBlob: FetchImageBlob = async (url) => {
  const response = await fetch(url)
  if (!response.ok) throw new Error(`image request failed: ${response.status}`)
  return response.blob()
}

// the host callbacks a core imports, keyed by their wasm import names
export type CoreImports = {
  peach_web_responder_invoke(node: number, action: number, phase: number): number
  peach_web_gesture_pointer(
    handle: bigint,
    phase: PointerPhase,
    pointer: number,
    count: number,
    contentTouch: number,
  ): void
  peach_web_request_frame(): void
  peach_web_focus(pointer: number): void
  peach_web_key(target: bigint, pointer: number): number
  peach_web_activate(target: bigint): void
  peach_web_close(target: bigint): void
  peach_web_text(
    target: bigint,
    before: number,
    kind: number,
    pointer: number,
    length: number,
  ): number
  peach_web_nested_scroll(event: number, result: number): void
  peach_web_load_resource(resource: number, pointer: number, length: number): void
}

// a linked core: its current memory and its exports by peach_core.h name
export type CoreLink = {
  buffer(): ArrayBufferLike
  exportOf(name: string): ((...args: (number | bigint)[]) => number | bigint) | undefined
}

const encoder = new TextEncoder()
const MAX_CONCURRENT_DECODES = 6

// PeachCore over a linked core: the host engine module links its own exports, so a One
// surface commits into the engine scene table with no second core
export async function linkWasmCore<P extends Painter>(
  link: (env: CoreImports) => CoreLink | Promise<CoreLink>,
  painter: (abi: WasmAbi) => P,
  fetchImageBlob: FetchImageBlob = fetchBlob,
  maxResourceLoads = MAX_CONCURRENT_DECODES,
): Promise<PeachCore & P & WasmHost> {
  let buffer: () => ArrayBufferLike = () => {
    throw new Error('core memory read before link')
  }
  const i64 = BigInt
  let html: WasmHtmlImports | undefined
  let nestedHandler: NestedScrollHandler | null = null
  let frameListener: (() => void) | null = null
  let decodeSlots = MAX_CONCURRENT_DECODES
  const waitingForDecode: Array<() => void> = []
  let activeResourceLoads = 0
  const queuedResourceLoads: Array<{ resource: number; url: string }> = []
  let coreDestroyed = false
  // the last node using an image can disappear while it waits for a slot or bytes.
  const released = (resource: number) =>
    coreDestroyed ||
    int('peach_resource_read', core, resource, scratch) === PeachStatus.staleHandle
  const loadResource = async (resource: number, url: string) => {
    activeResourceLoads++
    let decoding = false
    try {
      const loaded = extension.loadImage?.(resource, url)
      if (loaded) return await loaded
      const blob = await fetchImageBlob(url)
      if (released(resource)) return
      // a wide board can fetch ahead without holding more decoded bitmaps.
      const wait = !decodeSlots
      if (wait) await new Promise<void>((resume) => waitingForDecode.push(resume))
      else decodeSlots--
      decoding = true
      if (wait && released(resource)) return
      if (extension.imageBytes && blob.type.split(';', 1)[0] === 'image/svg+xml') {
        const bytes = new Uint8Array(await blob.arrayBuffer())
        if (!released(resource)) await extension.imageBytes(resource, bytes)
      } else {
        const bitmap = await createImageBitmap(blob, extension.decodeOptions?.(url))
        if (released(resource)) bitmap.close()
        else await extension.image(resource, bitmap, url)
      }
    } catch {
      if (!coreDestroyed) call('peach_web_resource', core, resource, 0, 0, 0, 0)
    } finally {
      if (decoding && !coreDestroyed) {
        const resume = waitingForDecode.shift()
        if (resume) resume()
        else decodeSlots++
      }
      activeResourceLoads--
      while (queuedResourceLoads.length) {
        const next = queuedResourceLoads.shift()!
        if (released(next.resource)) continue
        void loadResource(next.resource, next.url)
        break
      }
    }
  }
  let responder: ((node: number, action: number, phase: number) => number) | null = null
  const bytes = () => new Uint8Array(buffer())
  const view = () => new DataView(buffer())
  const u32 = (at = scratch) => view().getUint32(at, true)
  const f64 = (at = scratch) => view().getFloat64(at, true)
  const linked = await link({
    peach_web_responder_invoke(node: number, action: number, phase: number) {
      if (!responder) throw new Error('responder callback outside negotiation')
      return responder(node, action, phase)
    },
    peach_web_gesture_pointer(
      handle: bigint,
      phase: PointerPhase,
      pointer: number,
      count: number,
      contentTouch: number,
    ) {
      const records = view()
      const points = Array.from({ length: count }, (_, index): GesturePointer => {
        const at = pointer + 40 * index
        return {
          pointer: records.getUint32(at, true),
          stationary: records.getUint32(at + 4, true) !== 0,
          x: records.getFloat64(at + 8, true),
          y: records.getFloat64(at + 16, true),
          surfaceX: records.getFloat64(at + 24, true),
          surfaceY: records.getFloat64(at + 32, true),
        }
      })
      globalThis.peachGesturePointer(String(handle), phase, points, contentTouch !== 0)
    },
    peach_web_request_frame() {
      frameListener?.()
    },
    peach_web_focus: (pointer: number) => html?.peach_web_focus(pointer),
    peach_web_key: (target: bigint, pointer: number) =>
      html?.peach_web_key(target, pointer) ?? 0,
    peach_web_activate: (target: bigint) => html?.peach_web_activate(target),
    peach_web_close: (target: bigint) => html?.peach_web_close(target),
    peach_web_text: (
      target: bigint,
      before: number,
      kind: number,
      pointer: number,
      length: number,
    ) => html?.peach_web_text(target, before, kind, pointer, length) ?? 0,
    peach_web_nested_scroll(event: number, result: number) {
      const reply = nestedHandler?.(nestedEvent(view(), event))
      nestedReply(view(), result, reply)
    },
    peach_web_load_resource(resource: number, pointer: number, length: number) {
      if (coreDestroyed) return
      const url = decodeNativeText(bytes().subarray(pointer, pointer + length))
      if (activeResourceLoads < maxResourceLoads) void loadResource(resource, url)
      else queuedResourceLoads.push({ resource, url })
    },
  })
  buffer = linked.buffer
  const exports: Record<
    string,
    ((...args: (number | bigint)[]) => number | bigint) | undefined
  > = {}
  const call = (name: string, ...args: (number | bigint)[]): number | bigint => {
    const fn = (exports[name] ??= linked.exportOf(name))
    if (!fn) throw new Error(`core exports no ${name}`)
    return fn(...args)
  }
  const int = (name: string, ...args: (number | bigint)[]) => Number(call(name, ...args))

  const malloc = (size: number) => {
    const pointer = int('malloc', Math.max(size, 1))
    if (!pointer) throw new PeachError(PeachStatus.noMemory, 'core malloc failed')
    return pointer
  }
  const scratch = malloc(256)
  const eventBuffer = malloc(EVENT_BYTES * EVENT_CAP)
  let core = 0
  let extension: P
  const lastError = () => {
    const length = int('peach_core_last_error', core, scratch, 256)
    return decodeNativeText(bytes().subarray(scratch, scratch + Math.min(length, 255)))
  }
  const ok = (name: string, ...args: (number | bigint)[]) => {
    const status = int(name, ...args)
    if (status === PeachStatus.ok) return
    const message = core ? lastError() : ''
    throw new PeachError(statusOf(status), `${name}: ${message || `status ${status}`}`)
  }
  const transfer: { pointer: number; capacity: number }[] = []
  let transferDepth = 0
  const withTransfer = <T>(size: number, body: (pointer: number) => T): T => {
    const index = transferDepth
    let slot = transfer[index]
    if (!slot || slot.capacity < size) {
      const capacity = Math.max(256, size, (slot?.capacity ?? 0) * 2)
      const pointer = malloc(capacity)
      if (slot) call('free', slot.pointer)
      transfer[index] = slot = { pointer, capacity }
    }
    transferDepth++
    try {
      return body(slot.pointer)
    } finally {
      transferDepth--
    }
  }
  const withBytes = <T>(data: Uint8Array, body: (pointer: number) => T): T =>
    withTransfer(data.byteLength, (pointer) => {
      bytes().set(data, pointer)
      return body(pointer)
    })
  const withDesc = <T>(desc: RecognizerDesc, body: (pointer: number) => T): T =>
    withBytes(recognizerRecord(desc), (pointer) => {
      const v = view()
      const relocate = (field: number) => {
        const offset = v.getUint32(pointer + field, true)
        if (offset) v.setUint32(pointer + field, pointer + offset, true)
        return offset
      }
      for (const field of [152, 160, 168]) relocate(field)
      const groups = relocate(308)
      for (let i = 0; i < v.getUint32(pointer + 312, true); i++) {
        const group = groups + 12 * i
        const branches = relocate(group + 4)
        for (let j = 0; j < v.getUint32(pointer + group + 8, true); j++)
          relocate(branches + 8 * j)
      }
      return body(pointer)
    })
  const writeDevice = (device: PeachDevice) => {
    writeDeviceRecord(view(), scratch, device)
    return scratch
  }

  ok('peach_core_create', int('peach_web_services'), scratch)
  core = u32()

  const begin = (surface: PeachSurface): PeachTxn => {
    ok('peach_txn_begin', core, surface, scratch)
    const txn = u32()
    return {
      create(kind: NodeKind) {
        ok('peach_txn_create', txn, kind, scratch)
        return readHandle(view(), scratch)
      },
      insert(parent, child, before) {
        ok('peach_txn_insert', txn, i64(parent), i64(child), i64(before))
      },
      remove(child) {
        ok('peach_txn_remove', txn, i64(child))
      },
      release(node) {
        ok('peach_txn_release', txn, i64(node))
      },
      setStyle(node, record, replace) {
        if (record.byteLength % STYLE_ENTRY_BYTES)
          throw new PeachError(PeachStatus.schema, 'record length')
        withBytes(record, (pointer) =>
          ok(
            replace ? 'peach_txn_replace_style' : 'peach_txn_set_style',
            txn,
            i64(node),
            pointer,
            record.byteLength,
          ),
        )
      },
      setCssElement(node, record) {
        withBytes(record, (pointer) =>
          ok('peach_txn_css_element', txn, i64(node), pointer, record.byteLength),
        )
      },
      setCssSheet(op, id, position, record) {
        withBytes(record, (pointer) =>
          ok('peach_txn_css_sheet', txn, op, id, position, pointer, record.byteLength),
        )
      },
      setVector(node, record) {
        withBytes(record, (pointer) =>
          ok('peach_txn_set_vector', txn, i64(node), pointer, record.byteLength),
        )
      },
      setText(node, text) {
        const utf8 = encoder.encode(text)
        withBytes(utf8, (pointer) =>
          ok('peach_txn_set_text', txn, i64(node), pointer, utf8.byteLength),
        )
      },
      setPolyline(node, line) {
        const points = new Float64Array((line?.points.length ?? 0) * 2)
        line?.points.forEach((point, index) => points.set([point.x, point.y], index * 2))
        withBytes(new Uint8Array(points.buffer), (pointer) => {
          const v = view()
          ;(line?.color ?? [0, 0, 0, 0]).forEach((channel, index) =>
            v.setFloat64(scratch + index * 8, channel, true),
          )
          v.setFloat64(scratch + 32, line?.width ?? 0, true)
          v.setUint32(scratch + 40, line?.cap ?? 0, true)
          v.setUint32(scratch + 44, line?.join ?? 0, true)
          v.setFloat64(scratch + 48, line?.miterLimit ?? 1, true)
          v.setFloat64(scratch + 56, line?.trimStart ?? 0, true)
          v.setFloat64(scratch + 64, line?.trimEnd ?? 1, true)
          v.setUint32(scratch + 72, pointer, true)
          v.setUint32(scratch + 76, line?.points.length ?? 0, true)
          ok('peach_txn_set_polyline', txn, i64(node), scratch)
        })
      },
      setImage(node, resource) {
        ok('peach_txn_set_image', txn, i64(node), resource)
      },
      setScroll(node, props: ScrollProps) {
        withBytes(scrollRecord(props), (pointer) => {
          const v = view()
          if (props.snapOffsets.length)
            v.setUint32(pointer + 36, pointer + SCROLL_BYTES, true)
          ok('peach_txn_set_scroll', txn, i64(node), pointer)
        })
      },
      setList(node, props) {
        withBytes(listRecord(props), (pointer) => {
          const v = view()
          v.setUint32(scratch, props.keys.length, true)
          v.setFloat64(scratch + 8, props.estimate, true)
          v.setFloat64(scratch + 16, props.lead, true)
          v.setUint32(scratch + 24, props.keys.length ? pointer + 32 : 0, true)
          v.setUint32(scratch + 28, Number(props.followEnd ?? false), true)
          v.setUint32(
            scratch + 32,
            props.motion ? pointer + 32 + props.keys.length * 8 : 0,
            true,
          )
          ok('peach_txn_list_set', txn, i64(node), scratch)
        })
      },
      bindList(node, index) {
        ok('peach_txn_list_bind', txn, i64(node), index)
      },
      setAccessibility(node, bytes) {
        withBytes(bytes, (pointer) =>
          ok('peach_txn_set_accessibility', txn, i64(node), pointer, bytes.length),
        )
      },
      setParagraph(node, props: ParagraphProps) {
        if (props === DEFAULT_PARAGRAPH) {
          ok('peach_txn_set_paragraph', txn, i64(node), 0)
          return
        }
        withBytes(paragraphRecord(props), (pointer) =>
          ok('peach_txn_set_paragraph', txn, i64(node), pointer),
        )
      },
      addRecognizer(node, desc) {
        return withDesc(desc, (pointer) => {
          ok('peach_txn_add_recognizer', txn, i64(node), pointer, scratch)
          return readHandle(view(), scratch)
        })
      },
      setRecognizer(recognizer, desc) {
        withDesc(desc, (pointer) =>
          ok('peach_txn_set_recognizer', txn, i64(recognizer), pointer),
        )
      },
      removeRecognizer(recognizer) {
        ok('peach_txn_remove_recognizer', txn, i64(recognizer))
      },
      observe(node, bits) {
        ok('peach_txn_observe', txn, i64(node), bits)
      },
      commit() {
        ok('peach_txn_commit', txn)
      },
      abandon() {
        call('peach_txn_abandon', txn)
      },
    }
  }

  const abi = { core, scratch, bytes, view, call, int, ok, withBytes }
  extension = painter(abi)
  const mouse = new Set<PeachSurface>()
  const setMouse = (surface: PeachSurface, device: PeachDevice) =>
    device.personality ? mouse.delete(surface) : mouse.add(surface)
  const host: PeachCore & P & WasmHost = {
    ...extension,
    pendingImageCount: () => activeResourceLoads + queuedResourceLoads.length,
    pointerType: (surface) => (mouse.has(surface) ? 'mouse' : undefined),
    onFrameRequest(listener) {
      frameListener = listener
    },
    requestFrame() {
      frameListener?.()
    },
    nextFrame(surface, timeMs) {
      ok('peach_mount_next_frame', core, surface, timeMs, scratch)
      return f64()
    },
    advance(surface, timeMs) {
      ok('peach_mount_frame', core, surface, timeMs)
    },
    negotiateResponder(target, phase, invoke) {
      const previous = responder
      responder = invoke
      try {
        ok('peach_web_negotiate_responder', core, BigInt(target), phase, scratch)
        return readHandle(view(), scratch)
      } finally {
        responder = previous
      }
    },
    currentResponder: () => Number(call('peach_core_current_responder', core)),
    clearResponder: () => {
      call('peach_core_clear_responder', core)
    },
    abiVersion: int('peach_core_abi_version'),
    extension(name) {
      return withBytes(encoder.encode(name + '\0'), (pointer) =>
        int('peach_core_extension', pointer),
      )
    },
    styleSchema: () => int('peach_core_style_schema', core) >>> 0,
    createSurface(device) {
      ok('peach_surface_create', core, writeDevice(device), scratch + 128)
      const surface = u32(scratch + 128)
      setMouse(surface, device)
      return surface
    },
    appState(state, timeMs) {
      ok('peach_core_app_state', core, state, timeMs)
    },
    setDevice(surface, device) {
      ok('peach_surface_set_device', core, surface, writeDevice(device))
      setMouse(surface, device)
    },
    setRoot(surface, root) {
      ok('peach_surface_set_root', core, surface, i64(root))
    },
    destroySurface(surface) {
      clearSurfaceTables(host, surface)
      call('peach_surface_destroy', core, surface)
      mouse.delete(surface)
    },
    begin,
    applyCommit(surface, commands, payload, resultWords) {
      const output = Math.ceil((commands.byteLength + payload.byteLength) / 4) * 4
      return withTransfer(output + resultWords * 4, (pointer) => {
        new Uint32Array(buffer(), pointer, commands.length).set(commands)
        const data = pointer + commands.byteLength
        bytes().set(payload, data)
        const result = pointer + output
        ok(
          'peach_web_apply_commit',
          core,
          surface,
          pointer,
          commands.length,
          data,
          payload.byteLength,
          result,
          resultWords,
        )
        const words = new Uint32Array(buffer(), result, resultWords)
        return words.slice(0, 3 + 2 * (words[0]! + words[1]!) + words[2]!)
      })
    },
    scrollTo(node, x, y, allowOverflow = false) {
      ok('peach_core_scroll_to', core, i64(node), x, y, Number(allowOverflow))
    },
    animateScroll(node, x, y) {
      ok('peach_core_animate_scroll', core, i64(node), x, y)
    },
    querySelector(node, query, selector, compile) {
      const record = compile(selector, int('peach_core_style_schema', core) >>> 0)
      return withBytes(record, (pointer) => {
        const select = (out: number, capacity: number) =>
          int(
            'peach_css_query_selector',
            core,
            i64(node),
            query,
            pointer,
            record.length,
            out,
            capacity,
          )
        const count = select(0, 0)
        if (!count) return []
        return withTransfer(count * 8, (out) => {
          select(out, count)
          return Array.from(new BigUint64Array(buffer(), out, count), Number)
        })
      })
    },
    setNestedScrollHandler(handler) {
      ok('peach_web_set_nested_scroll_handler', core, handler ? 1 : 0)
      nestedHandler = handler
    },
    nestedScroll(request) {
      const bytes = new Uint8Array(NESTED_EVENT_BYTES + NESTED_RESULT_BYTES)
      bytes.set(nestedRequest(request))
      return withBytes(bytes, (pointer) => {
        ok('peach_core_nested_scroll', core, pointer, pointer + NESTED_EVENT_BYTES)
        return nestedResult(view(), pointer + NESTED_EVENT_BYTES)
      })
    },
    nodeFrame(node): PeachRect {
      ok('peach_node_frame', core, i64(node), scratch)
      return {
        x: f64(),
        y: f64(scratch + 8),
        width: f64(scratch + 16),
        height: f64(scratch + 24),
      }
    },
    nodeVector(node) {
      ok('peach_vector_read', core, i64(node), scratch, scratch + 4, scratch + 8)
      const pointer = u32()
      return bytes().slice(pointer, pointer + u32(scratch + 4))
    },
    nodeContentSize(node) {
      if (!int('peach_node_content_size', core, i64(node), scratch)) return
      return { width: f64(), height: f64(scratch + 8) }
    },
    wheel(surface, x, y, dx, dy, timeMs) {
      return int('peach_input_wheel', core, surface, x, y, dx, dy, timeMs, scratch) !== 0
    },
    wheelResolve(surface, held, prevented) {
      call('peach_input_wheel_resolve', core, surface, held, prevented ? 1 : 0)
    },
    hitTest(x, y, surface, root = 0) {
      return int('peach_mount_hit_test_in_root', core, surface, i64(root), x, y)
    },
    pointer(surface, phase: PointerPhase, pointer, x, y, timeMs) {
      ok('peach_input_pointer', core, surface, phase, pointerId(pointer), x, y, timeMs)
    },
    pointers(surface, phase, points, timeMs) {
      const data = pointerRecord(points)
      withBytes(data, (pointer) =>
        ok('peach_input_pointers', core, surface, phase, pointer, points.length, timeMs),
      )
    },
    hover(surface, phase: HoverPhase, pointer, x, y, timeMs) {
      ok('peach_input_hover', core, surface, phase, pointer, x, y, timeMs)
    },
    setRecognizerState(recognizer, state, pointers = -1) {
      ok('peach_core_set_recognizer_state', core, i64(recognizer), state, pointers)
    },
    drainEvents(): PeachEvent[] {
      const events: PeachEvent[] = []
      let valuesChanged = false
      for (;;) {
        const count = int('peach_core_drain_events', core, eventBuffer, EVENT_CAP)
        valuesChanged = readEvents(view(), eventBuffer, count, events) || valuesChanged
        if (count < EVENT_CAP) break
      }
      if (valuesChanged) valueBackends.get(host)?.sampleObservedValues?.()
      return dispatchNativeNodeEvents(events)
    },
    resourceCreate(url): PeachResource {
      const utf8 = encoder.encode(url)
      return withBytes(utf8, (pointer) => {
        ok('peach_resource_create', core, pointer, utf8.byteLength, scratch)
        return u32()
      })
    },
    resourceRead(resource) {
      ok('peach_resource_read', core, resource, scratch)
      return resourceInfo(u32(), f64(scratch + 8), f64(scratch + 16))
    },
    resourceRelease(resource) {
      call('peach_resource_release', core, resource)
    },
    motion(node, kernel, output, scroll) {
      withBytes(motionRecord(kernel, output), (pointer) => {
        const data = view()
        data.setUint32(pointer, pointer + 16, true)
        data.setUint32(pointer + 8, pointer + data.getUint32(pointer + 8, true), true)
        if (scroll)
          ok(
            'peach_closure_scroll_motion',
            core,
            i64(node),
            i64(scroll.node),
            scroll.axis === 'x' ? 1 : 0,
            pointer,
            output,
          )
        else ok('peach_closure_motion', core, i64(node), pointer, output)
      })
    },
    frame(surface, timeMs) {
      ok('peach_core_frame', core, surface, timeMs)
    },
    destroy() {
      coreDestroyed = true
      queuedResourceLoads.length = 0
      for (const resume of waitingForDecode.splice(0)) resume()
      call('peach_core_destroy', core)
      for (const slot of transfer) call('free', slot.pointer)
      call('free', eventBuffer)
      call('free', scratch)
    },
  }
  registerWasmRuntime(host, {
    ...abi,
    hasExport: (name) => linked.exportOf(name) !== undefined,
    withTransfer,
    setHtmlImports: (imports) => {
      html = imports
    },
  })
  return host
}

// closure-v1: the supplied font families, and the surface's Skia raster
export const closurePainter = ({
  core,
  scratch,
  bytes,
  view,
  ok,
  int,
  withBytes,
}: WasmAbi) => {
  const pixels = (surface: PeachSurface) => {
    ok('peach_closure_pixels', core, surface, scratch, scratch + 4)
    const v = view()
    const pointer = v.getUint32(scratch, true)
    return bytes().subarray(pointer, pointer + v.getUint32(scratch + 4, true))
  }
  const imagePixels = (
    resource: PeachResource,
    width: number,
    height: number,
    data: Uint8Array,
  ) =>
    withBytes(data, (pointer) =>
      int('peach_web_resource', core, resource, width, height, pointer, data.length),
    )
  return {
    imagePixels,
    imageBytes(resource: PeachResource, data: Uint8Array) {
      withBytes(data, (pointer) =>
        ok('peach_core_resource_ready', core, resource, pointer, data.length),
      )
    },
    fontZeroAdvance(family: string, size: number, weight: number, italic: number) {
      const name = encoder.encode(family)
      return withBytes(name, (pointer) =>
        int(
          'peach_closure_zero_advance',
          core,
          pointer,
          name.length,
          size,
          weight,
          italic,
        ),
      )
    },
    async font(data: Uint8Array, family?: string) {
      const name = encoder.encode(family ?? '')
      withBytes(name, (pointer) =>
        ok('peach_core_atom', core, pointer, name.byteLength, scratch),
      )
      const atom = view().getUint32(scratch, true)
      withBytes(data, (pointer) =>
        ok('peach_closure_font', core, atom, pointer, data.byteLength),
      )
    },
    // skia rasters the unpremultiplied pixels
    image(resource: PeachResource, bitmap: ImageBitmap) {
      const { width, height } = bitmap
      const context = new OffscreenCanvas(width, height).getContext('2d', {
        willReadFrequently: true,
      })!
      context.drawImage(bitmap, 0, 0)
      bitmap.close()
      const pixels = new Uint8Array(context.getImageData(0, 0, width, height).data.buffer)
      imagePixels(resource, width, height, pixels)
    },
    pixels(surface: PeachSurface) {
      return pixels(surface).slice()
    },
    present(surface: PeachSurface, context: CanvasRenderingContext2D) {
      const { buffer, byteOffset, byteLength } = pixels(surface)
      if (!(buffer instanceof ArrayBuffer))
        throw new Error('closure pixels in shared memory')
      const rgba = new Uint8ClampedArray(buffer, byteOffset, byteLength)
      const { width, height } = context.canvas
      context.putImageData(new ImageData(rgba, width, height), 0, 0)
    },
  }
}
