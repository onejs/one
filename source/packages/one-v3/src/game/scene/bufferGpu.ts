import { markUploaded, onAssetEvict } from '../assets'
import { bufferGpu, bufferStore } from './buffers'

// one GPU buffer per asset on the shared device, so every View and pass sees the same contents
const buffers = /* @__PURE__ */ new WeakMap<GPUDevice, Map<number, GPUBuffer>>()

function deviceBuffers(device: GPUDevice) {
  const byId = new Map<number, GPUBuffer>()
  buffers.set(device, byId)
  const flush = (id: number, data?: ArrayBufferView, offset = 0) => {
    const gpu = gpuBuffer(device, id)
    if (gpu && data)
      device.queue.writeBuffer(gpu, offset, data.buffer, data.byteOffset, data.byteLength)
  }
  bufferGpu.flush = flush
  // an app can release a shared buffer after the last view has closed
  const unsubscribe = onAssetEvict(({ kind, id }) => {
    if (kind !== 'buffer') return
    byId.get(id)?.destroy()
    byId.delete(id)
  })
  void device.lost.then(() => {
    unsubscribe()
    buffers.delete(device)
    if (bufferGpu.flush === flush) delete bufferGpu.flush
  })
  return byId
}

export function gpuBuffer(device: GPUDevice, id: number) {
  const item = bufferStore.resolve(id)
  if (!item) return undefined
  const byId = buffers.get(device) ?? deviceBuffers(device)
  let gpu = byId.get(item.id)
  if (!gpu) {
    gpu = device.createBuffer({
      size: Math.ceil(item.value.bytes / 4) * 4,
      usage:
        GPUBufferUsage.STORAGE |
        GPUBufferUsage.COPY_DST |
        GPUBufferUsage.COPY_SRC |
        GPUBufferUsage.VERTEX |
        GPUBufferUsage.INDIRECT,
    })
    byId.set(item.id, gpu)
    markUploaded(item.id, gpu.size, false)
  }
  const { pending } = item.value
  if (pending.length) {
    for (const op of pending) {
      if ('data' in op) device.queue.writeBuffer(gpu, op.offset, op.data)
      else void readback(device, gpu, op.offset, op.size).then(op.resolve, op.reject)
    }
    pending.length = 0
  }
  return gpu
}

async function readback(device: GPUDevice, gpu: GPUBuffer, offset: number, size: number) {
  // copy whole words even when the first element starts halfway through one.
  const prefix = offset % 4
  const staging = device.createBuffer({
    size: Math.ceil((prefix + size) / 4) * 4,
    usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ,
  })
  try {
    const encoder = device.createCommandEncoder()
    encoder.copyBufferToBuffer(gpu, offset - prefix, staging, 0, staging.size)
    device.queue.submit([encoder.finish()])
    await staging.mapAsync(GPUMapMode.READ)
    return staging.getMappedRange().slice(prefix, prefix + size)
  } finally {
    staging.destroy()
  }
}
