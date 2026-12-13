import type { PeachCore, PeachNode, PeachRecognizer } from '../web/coreContract'

export type ValueData =
  | { kind: 0; numbers: readonly [number, number, number, number] }
  | { kind: 1 | 2 | 3; bytes: Uint8Array }
export interface ValueBackend {
  create(data: ValueData): bigint
  source(id: bigint, record: Uint8Array): void
  inputs(id: bigint, inputs: readonly bigint[]): void
  get(id: bigint): ValueData
  release(id: bigint): void
  bindText(node: PeachNode, id: bigint): void
  bindStyle(node: PeachNode, field: number, unit: number, id: bigint): void
  bindGesture(handle: PeachRecognizer, values: Uint8Array, updates: boolean): void
  bindScroll(id: bigint, scroll: PeachNode, horizontal: boolean): void
  observeGesturePointers(handle: PeachRecognizer, mode: 0 | 1 | 2): void
  unbind(node: PeachNode, field: number): void
  platform(field: number): bigint
  write(bytes: Uint8Array): void
  flush(): void
  batchBegin(): void
  batchEnd(): void
  sampleObservedValues?(): void
  observe?(id: bigint, observed: boolean): boolean
}
export const valueBackends = new WeakMap<PeachCore, ValueBackend>()
export function attachValues<T extends PeachCore>(core: T, backend: ValueBackend): T {
  valueBackends.set(core, backend)
  return core
}
export function valueRecord(id: bigint, data: ValueData): Uint8Array {
  const bytes = new Uint8Array(
    48 + (data.kind === 0 ? 0 : Math.ceil(data.bytes.length / 8) * 8),
  )
  const view = new DataView(bytes.buffer)
  view.setBigUint64(0, id, true)
  view.setUint32(8, data.kind, true)
  if (data.kind === 0)
    data.numbers.forEach((n, i) => view.setFloat64(16 + i * 8, n, true))
  else {
    view.setUint32(12, data.bytes.length, true)
    bytes.set(data.bytes, 48)
  }
  return bytes
}
export function readValueRecord(bytes: Uint8Array): ValueData {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  const kind = view.getUint32(8, true)
  if (kind === 0)
    return {
      kind,
      numbers: [
        view.getFloat64(16, true),
        view.getFloat64(24, true),
        view.getFloat64(32, true),
        view.getFloat64(40, true),
      ],
    }
  if (kind !== 1 && kind !== 2 && kind !== 3) throw new Error('invalid core value kind')
  return { kind, bytes: bytes.slice(48, 48 + view.getUint32(12, true)) }
}
