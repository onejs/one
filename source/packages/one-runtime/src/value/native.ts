import { sampleObservedValues, sampleValuesOnFrames } from './client'
import { attachValues, readValueRecord, valueRecord } from './transport-shared'
import { attachWorkletLowerer, type WorkletLowerer } from './worklet'
import type { PeachCore } from '../web/coreContract'

declare global {
  var peachSampleValues: (() => void) | undefined
  function __peachValue(
    op: 'lowerWorkletKernel',
    ...args: Parameters<WorkletLowerer>
  ): ReturnType<WorkletLowerer>
  function __peachValue(op: 'source', id: string, record: Uint8Array): void
  function __peachValue(op: 'create', record: Uint8Array): string
  function __peachValue(op: 'inputs', id: string, inputs: Uint8Array): void
  function __peachValue(op: 'get', id: string): ArrayBuffer
  function __peachValue(op: 'platform', field: number): string
  function __peachValue(op: 'write', bytes: Uint8Array): void
  function __peachValue(op: 'flush'): void
  function __peachValue(op: 'batchBegin' | 'batchEnd'): void
  function __peachValue(op: 'observe', id: string, observed: number): boolean
  function __peachValue(op: 'takeChanged'): boolean
  function __peachValue(op: 'release', id: string): void
  function __peachValue(
    op: 'gesture',
    recognizer: string,
    outputs: Uint8Array,
    updates: boolean,
  ): void
  function __peachValue(op: 'gesturePointers', recognizer: string, mode: 0 | 1 | 2): void
  function __peachValue(op: 'scroll', id: string, node: string, horizontal: number): void
  function __peachValue(op: 'text', node: string, id: string): void
  function __peachValue(
    op: 'style',
    node: string,
    id: string,
    field: number,
    unit: number,
  ): void
  function __peachValue(op: 'unbind', node: string, field: number): void
}

export function attachNativeValues<T extends PeachCore>(
  core: T,
  surfacePlatform?: (field: number) => bigint,
): T {
  globalThis.peachSampleValues = sampleObservedValues
  sampleValuesOnFrames((sample) => requestAnimationFrame(sample))
  attachWorkletLowerer(core, (...args) => __peachValue('lowerWorkletKernel', ...args))
  return attachValues(core, {
    create: (data) => BigInt(__peachValue('create', valueRecord(0n, data))),
    source: (id, record) => __peachValue('source', String(id), record),
    inputs: (id, inputs) =>
      __peachValue(
        'inputs',
        String(id),
        new Uint8Array(BigUint64Array.from(inputs).buffer),
      ),
    get: (id) => readValueRecord(new Uint8Array(__peachValue('get', String(id)))),
    release: (id) => __peachValue('release', String(id)),
    bindText: (node, id) => __peachValue('text', String(node), String(id)),
    bindStyle: (node, field, unit, id) =>
      __peachValue('style', String(node), String(id), field, unit),
    bindGesture: (handle, values, updates) =>
      __peachValue('gesture', String(handle), values, updates),
    bindScroll: (id, scroll, horizontal) =>
      __peachValue('scroll', String(id), String(scroll), Number(horizontal)),
    observeGesturePointers: (handle, mode) =>
      __peachValue('gesturePointers', String(handle), mode),
    unbind: (node, field) => __peachValue('unbind', String(node), field),
    platform: surfacePlatform ?? ((field) => BigInt(__peachValue('platform', field))),
    write: (bytes) => __peachValue('write', bytes),
    flush: () => __peachValue('flush'),
    batchBegin: () => __peachValue('batchBegin'),
    batchEnd: () => __peachValue('batchEnd'),
    observe: (id, observed) => __peachValue('observe', String(id), Number(observed)),
  })
}
