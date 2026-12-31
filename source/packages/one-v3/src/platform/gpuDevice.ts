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
      const requiredFeatures = (
        [
          'indirect-first-instance',
          'rg11b10ufloat-renderable',
          'texture-compression-astc',
          'texture-compression-bc',
          'timestamp-query',
        ] as const
      ).filter((feature) => adapter.features.has(feature))
      const device = await adapter.requestDevice(
        requiredFeatures.length ? { requiredFeatures } : undefined,
      )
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
