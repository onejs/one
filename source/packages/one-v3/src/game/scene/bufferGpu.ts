import { markUploaded } from '../assets'
import { bufferGpu, bufferStore } from './buffers'

// one GPU buffer per asset on the shared device, so every View and pass sees the same contents
const buffers = /* @__PURE__ */ new WeakMap<GPUDevice, Map<number, GPUBuffer>>()

export function gpuBuffer(device: GPUDevice, id: number) {
  const item = bufferStore.resolve(id)
  if (!item) return undefined
  let byId = buffers.get(device)
  if (!byId) buffers.set(device, (byId = new Map()))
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
    bufferGpu.flush = (changed) => void gpuBuffer(device, changed)
  }
  const { writes, reads } = item.value
  for (const { offset, data } of writes.splice(0))
    device.queue.writeBuffer(gpu, offset, data)
  for (const { offset, size, done } of reads.splice(0)) {
    const staging = device.createBuffer({
      size: Math.ceil(size / 4) * 4,
      usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ,
    })
    const encoder = device.createCommandEncoder()
    encoder.copyBufferToBuffer(gpu, offset, staging, 0, staging.size)
    device.queue.submit([encoder.finish()])
    void staging.mapAsync(GPUMapMode.READ).then(() => {
      done(staging.getMappedRange().slice(0, size))
      staging.destroy()
    })
  }
  return gpu
}

export function dropGpuBuffer(device: GPUDevice, id: number) {
  const byId = buffers.get(device)
  byId?.get(id)?.destroy()
  byId?.delete(id)
}
