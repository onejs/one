import { PeachStatus } from '../web/coreContract'
import type { WasmAbi } from '../web/wasm-core'
import type { ValueBackend, ValueData } from './transport-shared'

export function createWasmValueBackend(abi: WasmAbi): ValueBackend {
  let gesturePointerClient = false
  const create = (data: ValueData) => {
    const record = new Uint8Array(48 + (data.kind === 0 ? 0 : data.bytes.length))
    const view = new DataView(record.buffer)
    view.setUint32(0, data.kind, true)
    if (data.kind === 0)
      data.numbers.forEach((n, i) => view.setFloat64(8 + i * 8, n, true))
    else {
      view.setUint32(44, data.bytes.length, true)
      record.set(data.bytes, 48)
    }
    return abi.withBytes(record, (pointer) => {
      abi.view().setUint32(pointer + 40, pointer + 48, true)
      abi.ok('peach_value_create', abi.core, pointer, abi.scratch)
      return abi.view().getBigUint64(abi.scratch, true)
    })
  }
  return {
    create,
    source: (id, record) =>
      abi.withBytes(record, (pointer) =>
        abi.ok('peach_value_source_record', abi.core, id, pointer, record.length),
      ),
    inputs: (id, inputs) =>
      abi.withBytes(new Uint8Array(BigUint64Array.from(inputs).buffer), (pointer) =>
        abi.ok('peach_value_inputs', abi.core, id, pointer, inputs.length),
      ),
    get(id) {
      abi.ok('peach_value_get', abi.core, id, abi.scratch)
      const view = abi.view(),
        at = abi.scratch
      const kind = view.getUint32(at, true)
      if (kind === 0)
        return {
          kind,
          numbers: [
            view.getFloat64(at + 8, true),
            view.getFloat64(at + 16, true),
            view.getFloat64(at + 24, true),
            view.getFloat64(at + 32, true),
          ],
        }
      if (kind !== 1 && kind !== 2 && kind !== 3)
        throw new Error('invalid core value kind')
      return {
        kind,
        bytes: abi
          .bytes()
          .slice(
            view.getUint32(at + 40, true),
            view.getUint32(at + 40, true) + view.getUint32(at + 44, true),
          ),
      }
    },
    release: (id) => abi.ok('peach_value_release', abi.core, id),
    observe: (id, observed) =>
      abi.int('peach_value_observe', abi.core, id, Number(observed)) === PeachStatus.ok,
    bindText: (node, id) => abi.ok('peach_value_bind_text', abi.core, BigInt(node), id),
    bindStyle: (node, field, unit, id) =>
      abi.ok('peach_value_bind_style', abi.core, BigInt(node), field, unit, id),
    bindGesture: (handle, values, updates) =>
      abi.withBytes(values, (pointer) =>
        abi.ok(
          'peach_value_bind_gesture',
          abi.core,
          BigInt(handle),
          pointer,
          Number(updates),
        ),
      ),
    bindScroll: (id, scroll, horizontal) =>
      abi.ok('peach_value_bind_scroll', abi.core, id, BigInt(scroll), Number(horizontal)),
    observeGesturePointers(handle, mode) {
      if (mode && !gesturePointerClient) {
        abi.ok('peach_web_install_gesture_pointer_client', abi.core)
        gesturePointerClient = true
      }
      abi.ok('peach_core_observe_gesture_pointers', abi.core, BigInt(handle), mode)
    },
    unbind: (node, field) => abi.ok('peach_value_unbind', abi.core, BigInt(node), field),
    platform(field) {
      abi.ok('peach_value_platform', abi.core, field, abi.scratch)
      return abi.view().getBigUint64(abi.scratch, true)
    },
    write: (bytes) =>
      abi.withBytes(bytes, (pointer) =>
        abi.ok('peach_value_write', abi.core, pointer, bytes.length),
      ),
    flush: () => abi.ok('peach_value_flush', abi.core),
    batchBegin: () => abi.ok('peach_value_batch_begin', abi.core),
    batchEnd: () => abi.ok('peach_value_batch_end', abi.core),
  }
}
