// one GPU device for every One surface: a Scene or shader that remounts reuses the
// shaders and pipelines already built on it instead of starting a new device.
let shared: Promise<GPUDevice | undefined> | undefined

export function gpuDevice(gpu: GPU) {
  return (shared ??= gpu
    .requestAdapter()
    .then(async (adapter) => {
      if (!adapter) {
        shared = undefined
        return undefined
      }
      const device = await adapter.requestDevice()
      void device.lost.then(() => {
        shared = undefined
      })
      return device
    })
    .catch((error) => {
      shared = undefined
      throw error
    }))
}
