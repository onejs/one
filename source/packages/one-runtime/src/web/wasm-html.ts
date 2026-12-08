import { attachWasmDomRoute } from '../core/web/dom-route-record'
import { readHandle } from '../core/web/handle'
import { wasmRuntime } from '../core/web/wasm-runtime'
import { readAccessibilityRecord } from './accessibility-record'
import { utf8 } from './client'
import {
  AccessibilityFlag,
  AccessibilityRelations,
  type AccessibilityDetails,
} from './coreContract'
import { decodeNativeText } from './wasm-memory'
import type {
  FocusOrigin,
  PeachCore,
  PeachFocusChange,
  PeachFocusClient,
  PeachHostKey,
  PeachHtmlGeometry,
  PeachNode,
  PeachSurface,
} from './coreContract'

export function attachWasmHtml<T extends PeachCore>(host: T) {
  attachWasmDomRoute(host)
  const { core, scratch, bytes, view, int, ok, withBytes, withTransfer, hasExport } =
    wasmRuntime(host)
  const i64 = BigInt
  const encoder = new TextEncoder()
  const writeText = (pointer: number, value: string) => {
    const memory = view()
    for (let index = 0; index < value.length; index++)
      memory.setUint16(pointer + index * 2, value.charCodeAt(index), true)
  }

  const methods: PeachHtmlGeometry &
    Partial<PeachCore> &
    Required<Pick<PeachCore, 'domTextDidEdit' | 'domTextComposition' | 'mediaMatch'>> & {
      cssMaskSupports(property: string, value: string): boolean
    } = {
    videoIntrinsicSize(source, signal) {
      if (signal.aborted || typeof document === 'undefined')
        return Promise.resolve(undefined)
      return new Promise((resolve) => {
        const video = document.createElement('video')
        const finish = (size?: { width: number; height: number }) => {
          signal.removeEventListener('abort', cancel)
          video.onloadedmetadata = null
          video.onerror = null
          video.removeAttribute('src')
          video.load()
          resolve(size)
        }
        const cancel = () => finish()
        signal.addEventListener('abort', cancel, { once: true })
        video.preload = 'metadata'
        video.onloadedmetadata = () =>
          finish({ width: video.videoWidth, height: video.videoHeight })
        video.onerror = cancel
        video.src = source
      })
    },
    accessibilityRecord(node) {
      const length = int('peach_accessibility_record_bytes', core, i64(node), 0, 0)
      if (!length) return undefined
      return withTransfer(length, (out) => {
        int('peach_accessibility_record_bytes', core, i64(node), out, length)
        return readAccessibilityRecord(bytes().slice(out, out + length))
      })
    },
    accessibilityDetails(node, props) {
      const text = (command: string) => {
        const length = int(command, core, i64(node), scratch, 256)
        if (length <= 256)
          return decodeNativeText(bytes().subarray(scratch, scratch + length))
        return withTransfer(length, (out) => {
          int(command, core, i64(node), out, length)
          return decodeNativeText(bytes().subarray(out, out + length))
        })
      }
      const handles = (out: number, count: number) =>
        Array.from({ length: count }, (_, index) => readHandle(view(), out + index * 8))
      const relations: AccessibilityDetails['relations'] = {}
      AccessibilityRelations.forEach((relation, index) => {
        if (
          !props[relation]?.length &&
          !(
            relation === 'labelledBy' &&
            (props.htmlLabel === 'control' || props.htmlLabel === 'fieldset')
          )
        )
          return
        const read = (out: number, cap: number) =>
          int('peach_accessibility_relation', core, i64(node), index, out, cap)
        const count = read(scratch, 32)
        if (!count) return
        relations[relation] =
          count <= 32
            ? handles(scratch, count)
            : withTransfer(count * 8, (out) => {
                read(out, count)
                return handles(out, count)
              })
      })
      return {
        name: text('peach_accessibility_label'),
        description: text('peach_accessibility_description'),
        liveText:
          (props.flags ?? 0) &
          (AccessibilityFlag.livePolite | AccessibilityFlag.liveAssertive)
            ? text('peach_accessibility_live_text')
            : undefined,
        relations,
      }
    },
    activateAccessibility(node) {
      ok('peach_accessibility_perform', core, i64(node), 0xffffffff)
    },
    cssMaskSupports(property, value) {
      const name = utf8(property)
      const source = utf8(value)
      const data = new Uint8Array(name.length + source.length)
      data.set(name)
      data.set(source, name.length)
      return withBytes(
        data,
        (pointer) =>
          !!int(
            'peach_css_mask_supports',
            pointer,
            name.length,
            pointer + name.length,
            source.length,
          ),
      )
    },
    animationTimes(node) {
      if (!hasExport('peach_node_css_animation_times')) return []
      const count = int('peach_node_css_animation_times', core, i64(node), 0, 0)
      const values = new Float64Array(count)
      if (count) {
        const result = new Uint8Array(values.buffer)
        withBytes(result, (pointer) => {
          int('peach_node_css_animation_times', core, i64(node), pointer, count)
          result.set(bytes().subarray(pointer, pointer + result.length))
        })
      }
      return values
    },
    computedStyle(node) {
      if (!hasExport('peach_node_computed_style')) return new Uint8Array()
      const size = int('peach_node_computed_style', core, i64(node), 0, 0)
      const result = new Uint8Array(size)
      if (size)
        withBytes(result, (pointer) => {
          int('peach_node_computed_style', core, i64(node), pointer, size)
          result.set(bytes().subarray(pointer, pointer + size))
        })
      return result
    },
    cssTextStyle(node) {
      if (!hasExport('peach_node_css_text_style')) return null
      if (!int('peach_node_css_text_style', core, i64(node), scratch)) return null
      const v = view()
      const at = (index: number) => v.getFloat64(scratch + index * 8, true)
      const rgba = (index: number): [number, number, number, number] => [
        at(index),
        at(index + 1),
        at(index + 2),
        at(index + 3),
      ]
      return {
        fontSize: at(0),
        color: rgba(1),
        caret: v.getUint32(scratch + 104, true) ? rgba(5) : null,
        placeholder: v.getUint32(scratch + 108, true) ? rgba(9) : null,
      }
    },
    computedValue(node, property) {
      const name = encoder.encode(property)
      return withBytes(name, (pointer) => {
        const read = (out: number, size: number) =>
          int(
            'peach_node_computed_value',
            core,
            i64(node),
            pointer,
            name.length,
            out,
            size,
          )
        const size = read(0, 0)
        if (!size) return ''
        return withTransfer(size, (out) => {
          read(out, size)
          return decodeNativeText(bytes().subarray(out, out + size))
        })
      })
    },
    cssReadState(node) {
      ok('peach_css_read_state', core, i64(node), scratch)
      return view().getUint32(scratch, true)
    },
    domText(node, command, request, reply) {
      const replyOffset = (request.length + 3) & ~3
      return withTransfer(replyOffset + reply.length, (pointer) => {
        bytes().set(request, pointer)
        const out = pointer + replyOffset
        const needed = int(
          'peach_dom_text',
          core,
          i64(node),
          command,
          pointer,
          request.length,
          out,
          reply.length,
        )
        if (needed && needed <= reply.length)
          reply.set(bytes().subarray(out, out + needed))
        return needed
      })
    },
    domTextDidEdit(node, value, start, end, kind, data) {
      withTransfer((value.length + (data?.length ?? 0)) * 2, (pointer) => {
        writeText(pointer, value)
        const replacement = data === null ? 0 : pointer + value.length * 2
        if (data !== null) writeText(replacement, data)
        int(
          'peach_dom_text_did_edit',
          core,
          i64(node),
          pointer,
          value.length,
          start,
          end,
          kind,
          replacement,
          data?.length ?? 0,
        )
      })
    },
    domTextComposition(node, phase, data) {
      withTransfer(data.length * 2, (pointer) => {
        writeText(pointer, data)
        int('peach_dom_text_composition', core, i64(node), phase, pointer, data.length)
      })
    },
    cssState(surface, node, set, clear) {
      ok('peach_css_state', core, surface, i64(node), set, clear)
    },
    cssViewTransition(surface, stage) {
      return hasExport('peach_css_view_transition')
        ? int('peach_css_view_transition', core, surface, stage)
        : 0
    },
    selection(surface, command, request, reply) {
      return withTransfer(request.byteLength + reply.byteLength, (pointer) => {
        bytes().set(request, pointer)
        const output = pointer + request.byteLength
        const length = int(
          'peach_selection_io',
          core,
          surface,
          command,
          pointer,
          request.byteLength,
          output,
          reply.byteLength,
        )
        if (length <= reply.byteLength)
          reply.set(bytes().subarray(output, output + length))
        return length
      })
    },
    mediaMatch(query) {
      return withBytes(query, (pointer) => {
        ok('peach_css_media_match', core, pointer, query.byteLength, scratch)
        return view().getUint32(scratch, true) !== 0
      })
    },
    nodeBoundingClientRect(node) {
      ok('peach_node_bounding_client_rect', core, i64(node), scratch)
      const v = view()
      return {
        x: v.getFloat64(scratch, true),
        y: v.getFloat64(scratch + 8, true),
        width: v.getFloat64(scratch + 16, true),
        height: v.getFloat64(scratch + 24, true),
      }
    },
    nodeGeometry(node) {
      ok('peach_node_read_geometry', core, i64(node), scratch)
      const v = view()
      const at = (index: number) => v.getFloat64(scratch + index * 8, true)
      const rect = (index: number) => ({
        x: at(index),
        y: at(index + 1),
        width: at(index + 2),
        height: at(index + 3),
      })
      return {
        clientRect: rect(0),
        offsetRect: rect(4),
        contentBox: rect(8),
        offsetParent: readHandle(v, scratch + 96),
        clientLeft: at(13),
        clientTop: at(14),
        clientWidth: at(15),
        clientHeight: at(16),
        scrollLeft: at(17),
        scrollTop: at(18),
        scrollWidth: at(19),
        scrollHeight: at(20),
      }
    },
    observeIntersection(id, target, root, margins, percentSides, thresholds) {
      withTransfer(8 * (4 + thresholds.length), (pointer) => {
        const v = view()
        ;[...margins, ...thresholds].forEach((value, index) =>
          v.setFloat64(pointer + index * 8, value, true),
        )
        ok(
          'peach_core_observe_intersection',
          core,
          id,
          i64(target),
          i64(root),
          pointer,
          percentSides,
          pointer + 32,
          thresholds.length,
        )
      })
    },
    unobserveIntersection(id) {
      ok('peach_core_unobserve_intersection', core, id)
    },
    readIntersection(id) {
      ok('peach_core_read_intersection', core, id, scratch)
      const v = view()
      const at = (index: number) => v.getFloat64(scratch + index * 8, true)
      const rect = (index: number) => ({
        x: at(index),
        y: at(index + 1),
        width: at(index + 2),
        height: at(index + 3),
      })
      return {
        bounds: rect(0),
        intersection: rect(4),
        root: rect(8),
        ratio: at(12),
        intersecting: v.getUint32(scratch + 104, true) !== 0,
      }
    },
    scrollIntoView(node, block, inline) {
      const count = int(
        'peach_node_scroll_into_view',
        core,
        i64(node),
        block,
        inline,
        0,
        0,
      )
      return withTransfer(count * 24, (pointer) => {
        int('peach_node_scroll_into_view', core, i64(node), block, inline, pointer, count)
        const v = view()
        return Array.from({ length: count }, (_, index) => ({
          node: readHandle(v, pointer + index * 24),
          x: v.getFloat64(pointer + index * 24 + 8, true),
          y: v.getFloat64(pointer + index * 24 + 16, true),
        }))
      })
    },
    nodeClientRects(node) {
      const count = int('peach_node_client_rects', core, i64(node), 0, 0)
      if (!count) return []
      return withTransfer(count * 32, (out) => {
        int('peach_node_client_rects', core, i64(node), out, count)
        const values = new Float64Array(view().buffer, out, count * 4)
        return Array.from({ length: count }, (_, index) => {
          const at = index * 4
          return {
            x: values[at]!,
            y: values[at + 1]!,
            width: values[at + 2]!,
            height: values[at + 3]!,
          }
        })
      })
    },
    cssAnimate(node, frames, timing) {
      const easing = encoder.encode(timing.easing)
      const input = new Uint8Array(frames.length + easing.length)
      input.set(frames)
      input.set(easing, frames.length)
      return withBytes(input, (pointer) =>
        int(
          'peach_css_animate',
          core,
          i64(node),
          pointer,
          frames.length,
          pointer + frames.length,
          easing.length,
          timing.duration,
          timing.delay,
          timing.iterations,
          timing.direction,
          timing.fill,
        ),
      )
    },
    cssAnimation(node, id, command, value) {
      const state = int(
        'peach_css_animation',
        core,
        i64(node),
        id,
        command,
        value,
        scratch,
      )
      const data = view()
      return [state, data.getFloat64(scratch, true), data.getFloat64(scratch + 8, true)]
    },
  }
  return Object.assign(host, methods)
}

// keyboard focus and host keys from the closure core's focus engine (core-abi/keyboard/focus.cpp)
export function attachWasmFocus<T extends PeachCore>(host: T) {
  const { core, scratch, bytes, view, int, ok, withTransfer, setHtmlImports } =
    wasmRuntime(host)
  const i64 = BigInt
  let focusClient: PeachFocusClient | null = null
  // peach_key_event in wasm32: four words, two utf-8 pointer and length pairs, the time
  const KEY_BYTES = 40
  const HOST_TEXT = 1 << 5
  const readChange = (pointer: number): PeachFocusChange => {
    const v = view()
    return {
      previous: readHandle(v, pointer),
      next: readHandle(v, pointer + 8),
      visible: v.getUint32(pointer + 16, true) !== 0,
    }
  }

  const readKey = (pointer: number): PeachHostKey => {
    const v = view()
    const modifiers = v.getUint32(pointer + 4, true)
    const text = (at: number) => {
      const start = v.getUint32(pointer + at, true)
      return decodeNativeText(
        bytes().subarray(start, start + v.getUint32(pointer + at + 4, true)),
      )
    }
    return {
      type: v.getUint32(pointer, true) ? 'keyup' : 'keydown',
      key: text(16),
      code: text(24),
      shiftKey: (modifiers & 1) !== 0,
      ctrlKey: (modifiers & 2) !== 0,
      altKey: (modifiers & 4) !== 0,
      metaKey: (modifiers & 8) !== 0,
      repeat: v.getUint32(pointer + 8, true) !== 0,
      isComposing: v.getUint32(pointer + 12, true) !== 0,
    }
  }

  setHtmlImports({
    peach_web_focus(pointer: number) {
      focusClient?.focus(readChange(pointer))
    },
    peach_web_key(target: bigint, pointer: number) {
      return focusClient?.key(Number(target), readKey(pointer)) ? 1 : 0
    },
    peach_web_activate(target: bigint) {
      focusClient?.activate(Number(target))
    },
    peach_web_close(target: bigint) {
      focusClient?.close(Number(target))
    },
    peach_web_text(
      target: bigint,
      before: number,
      kind: number,
      pointer: number,
      length: number,
    ) {
      if (!focusClient) return 0
      let data: string | null = null
      if (pointer) {
        data = ''
        const memory = view()
        for (let index = 0; index < length; index++)
          data += String.fromCharCode(memory.getUint16(pointer + index * 2, true))
      }
      return focusClient.text(Number(target), before !== 0, kind, data) ? 1 : 0
    },
  })
  const methods: Required<
    Pick<PeachCore, 'focus' | 'focused' | 'setFocusClient' | 'key'>
  > = {
    focus(surface: PeachSurface, node: PeachNode, origin: FocusOrigin) {
      ok('peach_focus_set', core, surface, i64(node), origin, scratch)
      return readChange(scratch)
    },
    focused(surface: PeachSurface) {
      const node = int('peach_focus_current', core, surface, scratch)
      return { node, visible: view().getUint32(scratch, true) !== 0 }
    },
    setFocusClient(client: PeachFocusClient | null) {
      ok('peach_web_set_focus_client', core, client ? 1 : 0)
      focusClient = client
    },
    key(surface: PeachSurface, key: PeachHostKey, hostText = false) {
      const name = utf8(key.key)
      const code = utf8(key.code)
      return withTransfer(KEY_BYTES + name.length + code.length + 8, (pointer) => {
        const v = view()
        v.setUint32(pointer, key.type === 'keyup' ? 1 : 0, true)
        v.setUint32(
          pointer + 4,
          Number(key.shiftKey) |
            (Number(key.ctrlKey) << 1) |
            (Number(key.altKey) << 2) |
            (Number(key.metaKey) << 3) |
            (hostText ? HOST_TEXT : 0),
          true,
        )
        v.setUint32(pointer + 8, Number(key.repeat), true)
        v.setUint32(pointer + 12, Number(key.isComposing), true)
        v.setUint32(pointer + 16, pointer + KEY_BYTES, true)
        v.setUint32(pointer + 20, name.length, true)
        v.setUint32(pointer + 24, pointer + KEY_BYTES + name.length, true)
        v.setUint32(pointer + 28, code.length, true)
        v.setFloat64(pointer + 32, performance.now(), true)
        bytes().set(name, pointer + KEY_BYTES)
        bytes().set(code, pointer + KEY_BYTES + name.length)
        const handled = (pointer + KEY_BYTES + name.length + code.length + 3) & ~3
        ok('peach_input_key', core, surface, pointer, handled)
        return view().getUint32(handled, true) !== 0
      })
    },
  }
  return Object.assign(host, methods)
}
