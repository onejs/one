import tgpu, { type TgpuSlot } from 'typegpu'
import * as d from 'typegpu/data'
import { AssetStore, type AssetOptions } from '../assets'

type BufferAsset = {
  count: number
  bytes: number
  /** reads and writes in submission order, with byte offsets */
  pending: (
    | { offset: number; data: Uint8Array<ArrayBuffer> }
    | {
        offset: number
        size: number
        resolve: (data: ArrayBuffer) => void
        reject: (error: unknown) => void
      }
  )[]
}

export type BufferSlot<S extends d.AnyWgslData = d.AnyWgslData> = {
  readonly schema: S
  readonly access: 'read' | 'write'
  readonly data: TgpuSlot<d.Infer<S>[]>
}

export type BufferBinding = { readonly slot: BufferSlot; readonly buffer: number }

export const bufferStore = /* @__PURE__ */ new AssetStore<BufferAsset>(
  'buffer',
  ({ bytes }) => bytes,
  true,
)

/** drain earlier operations before submitting an optional immediate write */
export const bufferGpu: {
  flush?: (id: number, data?: ArrayBufferView, offset?: number) => void
} = {}

function snapshot(data: ArrayBufferView) {
  const size = data.byteLength
  const copy = new Uint8Array(Math.ceil(size / 4) * 4)
  copy.set(new Uint8Array(data.buffer, data.byteOffset, size))
  return copy
}

export function buffer(
  schema: d.AnyWgslData,
  options: { count: number; data?: ArrayBufferView } & AssetOptions,
): number {
  const { count, data, ...asset } = options
  if (!Number.isSafeInteger(count) || count <= 0)
    throw new RangeError('Scene.buffer count must be a positive integer')
  const bytes = d.sizeOf(d.arrayOf(schema, count))
  if (data && data.byteLength > bytes)
    throw new RangeError('Scene.buffer data is larger than count elements')
  const id = bufferStore.register(
    {
      count,
      bytes,
      pending: data?.byteLength ? [{ offset: 0, data: snapshot(data) }] : [],
    },
    {
      ...asset,
      onDrop({ pending }) {
        for (const op of pending)
          if ('reject' in op) op.reject(new Error('Scene.buffer released before read'))
      },
    },
  )
  return id
}

function entry(id: number, offset: number, name: string) {
  const value = bufferStore.get(id)
  if (!value) throw new RangeError(`${name} requires a buffer asset`)
  const stride = value.bytes / value.count
  if (!Number.isSafeInteger(offset) || offset < 0 || offset > value.count)
    throw new RangeError(`${name} offset is outside the buffer`)
  return { value, stride }
}

export function writeBuffer(id: number, data: ArrayBufferView, offset = 0) {
  const { value, stride } = entry(id, offset, 'Scene.writeBuffer')
  const start = offset * stride
  const end = start + data.byteLength
  if (end > value.bytes)
    throw new RangeError('Scene.writeBuffer data runs past the end of the buffer')
  if (!data.byteLength) return
  // the GPU allocation is rounded up to a word. only pad past the last element.
  if (start % 4 || (end % 4 && end !== value.bytes))
    throw new RangeError(
      'Scene.writeBuffer must start and end on four-byte boundaries or end at the buffer limit',
    )
  // WebGPU snapshots the source on submission. only deferred and padded writes need a copy.
  if (bufferGpu.flush && data.byteLength % 4 === 0) {
    bufferGpu.flush(id, data, start)
    return
  }
  value.pending.push({ offset: start, data: snapshot(data) })
  bufferGpu.flush?.(id)
}

export function readBuffer(id: number, offset = 0, count?: number) {
  const { value, stride } = entry(id, offset, 'Scene.readBuffer')
  const length = count ?? value.count - offset
  if (!Number.isSafeInteger(length) || length < 0 || offset + length > value.count)
    throw new RangeError('Scene.readBuffer range runs past the end of the buffer')
  if (!length) return Promise.resolve(new ArrayBuffer(0))
  const size = length * stride
  return new Promise<ArrayBuffer>((resolve, reject) => {
    value.pending.push({ offset: offset * stride, size, resolve, reject })
    bufferGpu.flush?.(id)
  })
}

export function bufferSlot<S extends d.AnyWgslData>(
  schema: S,
  access: 'read' | 'write' = 'read',
): BufferSlot<S> {
  return Object.freeze({ schema, access, data: tgpu.slot<d.Infer<S>[]>() })
}
