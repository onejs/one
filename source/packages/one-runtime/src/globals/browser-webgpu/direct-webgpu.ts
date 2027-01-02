/// <reference types="@webgpu/types" />

export type WebGpuEnums = Readonly<Record<string, Readonly<Record<number, string>>>>

interface PrototypeClass {
  readonly prototype: object
}

export interface DirectWebGpuClasses {
  readonly GPUDevice: PrototypeClass
  readonly GPUTexture: PrototypeClass
  readonly GPURenderPipeline: PrototypeClass
  readonly GPUBuffer: PrototypeClass
  readonly GPUShaderModule: PrototypeClass
  readonly GPUQueue: PrototypeClass
  readonly GPUSupportedFeatures: PrototypeClass
  readonly GPUCommandEncoder: PrototypeClass
  readonly GPUComputePassEncoder: PrototypeClass
  readonly GPURenderPassEncoder: PrototypeClass
  readonly GPUComputePipeline?: PrototypeClass
  readonly GPURenderBundleEncoder?: PrototypeClass
  readonly GPUQuerySet?: PrototypeClass
  readonly GPUCanvasContext?: PrototypeClass
  readonly GPUValidationError?: abstract new (...args: never[]) => unknown
  readonly GPUOutOfMemoryError?: abstract new (...args: never[]) => unknown
  readonly GPUInternalError?: abstract new (...args: never[]) => unknown
}

class UnavailableGpuError {}

function unavailableWebGpuMethod(): never {
  throw new Error('WebGPU is unavailable in this CanvasKit runtime')
}

function bindMethod(method: (...args: never[]) => unknown) {
  return Function.prototype.call.bind(method)
}

function bindPrototypeMethod(holder: PrototypeClass | undefined, name: string) {
  const method: unknown = holder ? Reflect.get(holder.prototype, name) : undefined
  if (typeof method !== 'function') return unavailableWebGpuMethod
  return Function.prototype.call.bind(method)
}

function browserWebGpuClasses(): DirectWebGpuClasses | undefined {
  if (typeof GPUDevice !== 'function') return undefined
  return {
    GPUDevice,
    GPUTexture,
    GPURenderPipeline,
    GPUBuffer,
    GPUShaderModule,
    GPUQueue,
    GPUSupportedFeatures,
    GPUCommandEncoder,
    GPUComputePassEncoder,
    GPURenderPassEncoder,
    GPUComputePipeline:
      typeof GPUComputePipeline === 'function' ? GPUComputePipeline : undefined,
    GPURenderBundleEncoder:
      typeof GPURenderBundleEncoder === 'function' ? GPURenderBundleEncoder : undefined,
    GPUQuerySet: typeof GPUQuerySet === 'function' ? GPUQuerySet : undefined,
    GPUCanvasContext:
      typeof GPUCanvasContext === 'function' ? GPUCanvasContext : undefined,
    GPUValidationError:
      typeof GPUValidationError === 'function' ? GPUValidationError : undefined,
    GPUOutOfMemoryError:
      typeof GPUOutOfMemoryError === 'function' ? GPUOutOfMemoryError : undefined,
    GPUInternalError:
      typeof GPUInternalError === 'function' ? GPUInternalError : undefined,
  }
}

// webkit frees a destroyed texture's metal memory when its js wrappers are collected.
// JSC's Heap::collectIfNecessaryOrDefer skips GC when lastOversized / bytesAllocatedThisCycle > 1/3
// (oversizedAllocationThreshold = 64 KiB) and Heap::addReference checks GC before didAllocate.
// flush any pending full GC with a tiny buffer on stack ([B, K, K]), trigger an eden GC with B
// on the C++ stack ([B, K, B]) so remainingHeapSize drops below 1/3 and sets shouldDoFullCollection,
// drop B on return, and flush the full GC with K on stack ([K, K]) so maxHeapSize resets cleanly
// with zero physical pages faulted.
const MIN_COLLECTED_TEXTURE_BYTES = 64 * 1024
const AUTO_COLLECT_BYTES = 48 * 1024 * 1024
const AUTO_COLLECT_DEBOUNCE_MS = 150
const AUTO_COLLECT_COOLDOWN_MS = 1500
const DESKTOP_TRIM_BYTES = [1024 * 1024 * 1024, 1024 * 1024 * 1024] as const
const CONSTRAINED_TRIM_BYTES = [256 * 1024 * 1024, 512 * 1024 * 1024] as const
const TRIM_TRIGGER_BYTES = 128 * 1024
const TRIM_ESCALATION_MS = 80
function pulseBuffer(bytes: number): boolean {
  try {
    return new ArrayBuffer(bytes).byteLength !== 0
  } catch {
    return false
  }
}
export function pulseWebKitFullCollection(pulseBytes: number): boolean {
  return (
    pulseBuffer(pulseBytes) &&
    pulseBuffer(TRIM_TRIGGER_BYTES) &&
    pulseBuffer(TRIM_TRIGGER_BYTES) &&
    pulseBuffer(pulseBytes) &&
    pulseBuffer(TRIM_TRIGGER_BYTES) &&
    pulseBuffer(pulseBytes) &&
    pulseBuffer(TRIM_TRIGGER_BYTES) &&
    pulseBuffer(TRIM_TRIGGER_BYTES)
  )
}
export function pulseWebKitHostCollection(constrained: boolean): boolean {
  if (constrained) {
    const first = pulseWebKitFullCollection(CONSTRAINED_TRIM_BYTES[0])
    return pulseWebKitFullCollection(CONSTRAINED_TRIM_BYTES[1]) || first
  }
  return pulseWebKitFullCollection(DESKTOP_TRIM_BYTES[0])
}
function destroyAndCollect(
  create: (device: GPUDevice, descriptor: GPUTextureDescriptor) => GPUTexture,
  destroy: (texture: GPUTexture) => void,
  desktopHeap: boolean,
) {
  let waiting = 0
  let destroyedSinceCollect = false
  let nextTextureSeq = 0
  let nextCanaryGen = 0
  let activeCanaryGen = 0
  let activeCanarySeq = Infinity
  let activePumpId = 0
  let lastCollectAt = 0
  let escalationTimer: ReturnType<typeof setTimeout> | undefined
  let autoCollectTimer: ReturnType<typeof setTimeout> | undefined
  const textureAge = new WeakMap<GPUTexture, number>()
  const canaryToken = {}
  const pulseSizes = desktopHeap ? DESKTOP_TRIM_BYTES : CONSTRAINED_TRIM_BYTES
  const cancelPending = () => {
    activePumpId++
    if (autoCollectTimer !== undefined) {
      clearTimeout(autoCollectTimer)
      autoCollectTimer = undefined
    }
    if (escalationTimer !== undefined) {
      clearTimeout(escalationTimer)
      escalationTimer = undefined
      if (activeCanaryGen !== 0) destroyedSinceCollect = true
    }
  }
  const canaryRegistry =
    typeof FinalizationRegistry === 'function'
      ? new FinalizationRegistry<number>((gen) => {
          if (gen !== activeCanaryGen) return
          const duringEscalation = escalationTimer !== undefined
          activeCanaryGen = 0
          activeCanarySeq = Infinity
          if (!duringEscalation) {
            waiting = 0
            destroyedSinceCollect = false
          }
          cancelPending()
          if (waiting >= AUTO_COLLECT_BYTES) scheduleAutoCollect()
        })
      : null
  const collectPending = () => {
    cancelPending()
    if (!destroyedSinceCollect) return
    waiting = 0
    destroyedSinceCollect = false
    lastCollectAt = Date.now()
    if (!canaryRegistry || activeCanaryGen === 0) {
      pulseWebKitFullCollection(pulseSizes[0])
      return
    }
    const pumpId = ++activePumpId
    let attempt = 0
    const pump = () => {
      escalationTimer = undefined
      if (pumpId !== activePumpId || activeCanaryGen === 0) {
        if (waiting >= AUTO_COLLECT_BYTES) scheduleAutoCollect()
        return
      }
      if (attempt >= pulseSizes.length) {
        if (waiting >= AUTO_COLLECT_BYTES) scheduleAutoCollect()
        return
      }
      const pulseBytes = pulseSizes[attempt++]!
      if (!pulseWebKitFullCollection(pulseBytes)) return
      if (pumpId !== activePumpId || activeCanaryGen === 0) {
        if (waiting >= AUTO_COLLECT_BYTES) scheduleAutoCollect()
        return
      }
      if (attempt >= pulseSizes.length) {
        if (waiting >= AUTO_COLLECT_BYTES) scheduleAutoCollect()
        return
      }
      escalationTimer = setTimeout(pump, TRIM_ESCALATION_MS)
    }
    pump()
  }
  const scheduleAutoCollect = () => {
    if (autoCollectTimer !== undefined || escalationTimer !== undefined) return
    const delay = Math.max(
      AUTO_COLLECT_DEBOUNCE_MS,
      AUTO_COLLECT_COOLDOWN_MS - (Date.now() - lastCollectAt),
    )
    autoCollectTimer = setTimeout(() => {
      autoCollectTimer = undefined
      if (waiting >= AUTO_COLLECT_BYTES) collectPending()
    }, delay)
  }
  return {
    cancelPending,
    create(device: GPUDevice, descriptor: GPUTextureDescriptor) {
      const texture = create(device, descriptor)
      textureAge.set(texture, ++nextTextureSeq)
      return texture
    },
    destroy(texture: GPUTexture) {
      const bytes =
        texture.width *
        texture.height *
        texture.depthOrArrayLayers *
        texture.sampleCount *
        (texture.format.startsWith('rgba16') ? 8 : 4)
      waiting += Math.max(MIN_COLLECTED_TEXTURE_BYTES, bytes)
      destroyedSinceCollect = true
      const seq = textureAge.get(texture) ?? ++nextTextureSeq
      textureAge.delete(texture)
      // track the oldest uncollected destroyed texture so an eden collection of a
      // newly created scratch texture never masquerades as an old-space sweep.
      if (canaryRegistry && (activeCanaryGen === 0 || seq < activeCanarySeq)) {
        if (activeCanaryGen !== 0) canaryRegistry.unregister(canaryToken)
        activeCanaryGen = ++nextCanaryGen
        activeCanarySeq = seq
        canaryRegistry.register(texture, activeCanaryGen, canaryToken)
      }
      destroy(texture)
      if (waiting >= AUTO_COLLECT_BYTES) scheduleAutoCollect()
    },
    collectPending,
  }
}

// a collection can still leave more than a gigabyte waiting on a desktop heap, so a large render
// target goes to the next request for the same kind instead, blank as a new texture is.
const REUSED_TEXTURE_BYTES = 1024 * 1024
const KEPT_TEXTURE_BYTES = 48 * 1024 * 1024
const CONSTRAINED_KEPT_TEXTURE_BYTES = 24 * 1024 * 1024
const KEPT_OF_A_KIND = 2
const KEPT_MS = 2000
const RENDER_ATTACHMENT = 0x10
const TRANSIENT_ATTACHMENT = 0x20
function reuseRenderTargets(
  create: (device: GPUDevice, descriptor: GPUTextureDescriptor) => GPUTexture,
  destroy: (texture: GPUTexture) => void,
  maxKeptBytes = KEPT_TEXTURE_BYTES,
) {
  // late releases from a previous device must never enter the current pool.
  let reusable = new WeakSet<GPUDevice | GPUTexture>()
  const kept = new Map<string, GPUTexture[]>()
  let keptBytes = 0
  let expiry: ReturnType<typeof setTimeout> | undefined
  const bytesOf = (texture: GPUTexture) => texture.width * texture.height * 4
  const kindOf = (width: number, height: number, format: string, usage: number) =>
    `${width} ${height} ${format} ${usage}`
  const release = () => {
    clearTimeout(expiry)
    expiry = undefined
    for (const textures of kept.values()) for (const texture of textures) destroy(texture)
    kept.clear()
    keptBytes = 0
  }
  return {
    release,
    create(device: GPUDevice, descriptor: GPUTextureDescriptor) {
      if (!reusable.has(device)) {
        release()
        reusable = new WeakSet([device])
      }
      const { size, format, usage } = descriptor
      if (
        !('width' in size) ||
        (size.depthOrArrayLayers ?? 1) !== 1 ||
        (size.height ?? 1) * size.width * 4 < REUSED_TEXTURE_BYTES ||
        !format.endsWith('8unorm') ||
        (usage & (RENDER_ATTACHMENT | TRANSIENT_ATTACHMENT)) !== RENDER_ATTACHMENT ||
        descriptor.dimension !== '2d' ||
        descriptor.textureBindingViewDimension !== undefined ||
        descriptor.mipLevelCount !== 1 ||
        descriptor.sampleCount !== 1 ||
        [...(descriptor.viewFormats ?? [])].length > 0
      )
        return create(device, descriptor)
      const kind = kindOf(size.width, size.height ?? 1, format, usage)
      const textures = kept.get(kind)
      let texture = textures?.pop()
      if (texture) {
        if (!textures?.length) kept.delete(kind)
        keptBytes -= bytesOf(texture)
        const label = descriptor.label ?? ''
        if (texture.label !== label) texture.label = label
        const encoder = device.createCommandEncoder()
        encoder
          .beginRenderPass({
            colorAttachments: [
              { view: texture.createView(), loadOp: 'clear', storeOp: 'store' },
            ],
          })
          .end()
        device.queue.submit([encoder.finish()])
      } else texture = create(device, descriptor)
      reusable.add(texture)
      return texture
    },
    destroy(texture: GPUTexture) {
      const bytes = bytesOf(texture)
      if (!reusable.delete(texture) || keptBytes + bytes > maxKeptBytes) {
        destroy(texture)
        return
      }
      const kind = kindOf(texture.width, texture.height, texture.format, texture.usage)
      const textures = kept.get(kind) ?? []
      if (textures.length === KEPT_OF_A_KIND) {
        destroy(texture)
        return
      }
      kept.set(kind, textures)
      textures.push(texture)
      keptBytes += bytes
      clearTimeout(expiry)
      expiry = setTimeout(release, KEPT_MS)
    },
  }
}

export function prepareDirectWebGpu(
  enums: WebGpuEnums,
  classes?: DirectWebGpuClasses,
  useCanvasPrototype = true,
  reuseTextures: boolean | 'constrained' = false,
) {
  const formats = enums['texture format']
  if (!formats) throw new Error('missing WebGPU texture format table')
  const webGpu = classes ?? browserWebGpuClasses()
  const decode = TextDecoder.prototype.decode.bind(
    new TextDecoder('utf-8', { ignoreBOM: true }),
  )
  const encode = TextEncoder.prototype.encode.bind(new TextEncoder())
  const clearColors = Array.from({ length: 8 }, () => ({ r: 0, g: 0, b: 0, a: 0 }))
  const cache: {
    missing: undefined
    memory: WebAssembly.Memory | undefined
    heap: Uint8Array
    words: Uint32Array
    resolveFuture: WebAssembly.ExportValue | undefined
    rejectFuture: WebAssembly.ExportValue | undefined
    [key: string]: unknown
  } = {
    missing: undefined,
    memory: undefined,
    heap: new Uint8Array(0),
    words: new Uint32Array(0),
    byteViewType: Uint8Array,
    wordViewType: Uint32Array,
    byteViewArgs: [undefined],
    commands: [],
    commandEncoder: {},
    renderPass: {},
    colorArrays: Array.from({ length: 9 }, (_, count) => Array(count).fill(undefined)),
    attachments: clearColors.map((clearValue) => ({ clearValue })),
    depthAttachment: {},
    timestamps: {},
    clearColors,
    blendColor: { r: 0, g: 0, b: 0, a: 0 },
    copySourceTexture: {},
    copySourceOrigin: {},
    copyDestinationTexture: {},
    copyDestinationOrigin: {},
    copyBuffer: {},
    copyExtent: {},
    writeLayout: {},
    externalImageSource: {},
    externalImageDest: {},
    canvasConfig: {},
    premultipliedAlphaMode: 'premultiplied',
    srgbColorSpace: 'srgb',
    newBuffer: {},
    textureDescriptor: {},
    viewDescriptor: {},
    viewFormatList: [],
    samplerDescriptor: {},
    querySetDescriptor: {},
    formatIds: Object.fromEntries(
      Object.entries(formats).map(([id, name]) => [name, Number(id)]),
    ),
    identitySwizzle: ['r', 'g', 'b', 'a'],
    swizzleChannels: ['', '', '', ''],
    emptyString: '',
    autoLayout: 'auto',
    emptyArguments: [],
    singleArg: [undefined],
    boolTrue: true,
    boolFalse: false,
    objectType: Object,
    arrayType: Array,
    bindGroupDescriptor: {},
    bindGroupEntries: [],
    computePass: {},
    bundleEncoderDescriptor: {},
    bundleColorFormats: [],
    bundleDescriptor: {},
    bundles: [],
    externalTextureDescriptor: {},
    resolveFuture: undefined,
    rejectFuture: undefined,
    validationError: webGpu?.GPUValidationError ?? UnavailableGpuError,
    memoryError: webGpu?.GPUOutOfMemoryError ?? UnavailableGpuError,
    internalError: webGpu?.GPUInternalError ?? UnavailableGpuError,
    abortErrorName: 'AbortError',
    pipelineValidationReason: 'validation',
    shaderError: 'error',
    shaderWarning: 'warning',
  }
  const hasValue = (key: string): boolean => Object.hasOwn(cache, key)
  const proto = (holder: PrototypeClass | undefined) => (name: string) =>
    bindPrototypeMethod(holder, name)
  const canvasCtx =
    useCanvasPrototype && webGpu?.GPUCanvasContext ? proto(webGpu.GPUCanvasContext) : null
  const dev = proto(webGpu?.GPUDevice)
  const webkit = /AppleWebKit(?!.*Chrom)/.test(globalThis.navigator?.userAgent ?? '')
  const desktopHeap = reuseTextures === true
  const rawCreateTexture = dev('createTexture')
  // webkit has the flag, but on Macs, iPads and iPhones its gpu process can die on the first
  // full 3D frame the simulator draws with it.
  const hostSupportsTransientAttachment =
    !(webkit && reuseTextures) &&
    typeof GPUTextureUsage !== 'undefined' &&
    Reflect.get(GPUTextureUsage, 'TRANSIENT_ATTACHMENT') === TRANSIENT_ATTACHMENT
  const createNewTexture = hostSupportsTransientAttachment
    ? rawCreateTexture
    : (device: GPUDevice, descriptor: GPUTextureDescriptor) => {
        if (descriptor && (descriptor.usage & TRANSIENT_ATTACHMENT) !== 0) {
          descriptor.usage &= ~TRANSIENT_ATTACHMENT
        }
        return rawCreateTexture(device, descriptor)
      }
  const tex = proto(webGpu?.GPUTexture)
  // perf: injected wire textures release their handles on destroy. only the
  // realm holding WebKit's Metal textures needs the large collection pulses.
  const collector =
    webkit && !classes
      ? destroyAndCollect(createNewTexture, tex('destroy'), desktopHeap)
      : null
  const createTrackedTexture = collector ? collector.create : createNewTexture
  const destroyNow = collector ? collector.destroy : tex('destroy')
  const textures =
    webkit && reuseTextures !== false
      ? reuseRenderTargets(
          createTrackedTexture,
          destroyNow,
          desktopHeap ? KEPT_TEXTURE_BYTES : CONSTRAINED_KEPT_TEXTURE_BYTES,
        )
      : { create: createTrackedTexture, destroy: destroyNow, release: () => {} }
  const queue = proto(webGpu?.GPUQueue)
  const buf = proto(webGpu?.GPUBuffer)
  const enc = proto(webGpu?.GPUCommandEncoder)
  const comp = proto(webGpu?.GPUComputePassEncoder)
  const pass = proto(webGpu?.GPURenderPassEncoder)
  const bundle = proto(webGpu?.GPURenderBundleEncoder)
  const setIndexBuffer = pass('setIndexBuffer')
  const setVertexBuffer = pass('setVertexBuffer')
  const clearBuffer = enc('clearBuffer')
  const mapBuffer = buf('mapAsync')
  const bundleSetIndexBuffer = bundle('setIndexBuffer')
  const bundleSetVertexBuffer = bundle('setVertexBuffer')
  const imports = {
    bootstrapValue(address: number, length: number, object: number) {
      const key = decode(cache.heap.slice(address, address + length))
      if (!object) return key
      if (hasValue(key)) return cache[key]
      if (Object.hasOwn(enums, key)) return enums[key]
      throw new Error(`unknown direct WebGPU bootstrap value ${key}`)
    },
    getIndex: Reflect.get,
    getValue: Reflect.get,
    getNumber: Reflect.get,
    setIndex: Reflect.set,
    setIndexNumber: Reflect.set,
    sameValue: Object.is,
    apply: Reflect.apply,
    setValue: Reflect.set,
    setNumber: Reflect.set,
    construct: Reflect.construct,
    subarray: bindMethod(Uint8Array.prototype.subarray),
    slice: bindMethod(Uint8Array.prototype.slice),
    decode,
    monotonicNow: performance.now.bind(performance),
    realtimeNow: Date.now,
    encode,
    copyBytes: bindMethod(Uint8Array.prototype.set),
    bindCompletion: bindMethod(Function.prototype.bind),
    then: bindMethod(Promise.prototype.then),
    isInstance: bindMethod(Function.prototype[Symbol.hasInstance]),
    atomicLoad: Atomics.load,
    atomicAdd: Atomics.add,
    atomicSub: Atomics.sub,
    atomicStore: Atomics.store,
    atomicNotify: Atomics.notify,
    createCommandEncoder: dev('createCommandEncoder'),
    createBuffer: dev('createBuffer'),
    createSampler: dev('createSampler'),
    createQuerySet: dev('createQuerySet'),
    createTexture: textures.create,
    createTextureView: tex('createView'),
    canvasTexture: canvasCtx
      ? canvasCtx('getCurrentTexture')
      : (c: Pick<GPUCanvasContext, 'getCurrentTexture'>) => c.getCurrentTexture(),
    configureCanvas: canvasCtx
      ? canvasCtx('configure')
      : (c: Pick<GPUCanvasContext, 'configure'>, cfg: GPUCanvasConfiguration) =>
          c.configure(cfg),
    unconfigureCanvas: canvasCtx
      ? canvasCtx('unconfigure')
      : (c: Pick<GPUCanvasContext, 'unconfigure'>) => c.unconfigure(),
    copyExternalImageToTexture: queue('copyExternalImageToTexture'),
    createComputePipeline: dev('createComputePipeline'),
    createBindGroup: dev('createBindGroup'),
    pipelineBindGroupLayout: bindPrototypeMethod(
      webGpu?.GPURenderPipeline,
      'getBindGroupLayout',
    ),
    joinSwizzle: bindMethod(Array.prototype.join),
    destroyBuffer: buf('destroy'),
    mapBufferWhole: mapBuffer,
    mapBufferSized: mapBuffer,
    getMappedRange: buf('getMappedRange'),
    unmapBuffer: buf('unmap'),
    pushErrorScope: dev('pushErrorScope'),
    popErrorScope: dev('popErrorScope'),
    getCompilationInfo: bindPrototypeMethod(
      webGpu?.GPUShaderModule,
      'getCompilationInfo',
    ),
    onSubmittedWorkDone: queue('onSubmittedWorkDone'),
    destroyTexture: textures.destroy,
    hasFeature: bindPrototypeMethod(webGpu?.GPUSupportedFeatures, 'has'),
    beginRenderPass: enc('beginRenderPass'),
    beginComputePass: enc('beginComputePass'),
    resolveQuerySet: enc('resolveQuerySet'),
    writeTimestamp: enc('writeTimestamp'),
    computeSetPipeline: comp('setPipeline'),
    computeSetBindGroup: comp('setBindGroup'),
    dispatchWorkgroups: comp('dispatchWorkgroups'),
    dispatchWorkgroupsIndirect: comp('dispatchWorkgroupsIndirect'),
    endComputePass: comp('end'),
    clearBufferWhole: clearBuffer,
    clearBufferSized: clearBuffer,
    copyBufferToBuffer: enc('copyBufferToBuffer'),
    copyBufferToTexture: enc('copyBufferToTexture'),
    copyTextureToBuffer: enc('copyTextureToBuffer'),
    copyTextureToTexture: enc('copyTextureToTexture'),
    writeBuffer: queue('writeBuffer'),
    writeTexture: queue('writeTexture'),
    setPipeline: pass('setPipeline'),
    draw: pass('draw'),
    drawIndexed: pass('drawIndexed'),
    drawIndirect: pass('drawIndirect'),
    drawIndexedIndirect: pass('drawIndexedIndirect'),
    setBindGroup: pass('setBindGroup'),
    setBlendConstant: pass('setBlendConstant'),
    setIndexBufferWhole: setIndexBuffer,
    setIndexBufferSized: setIndexBuffer,
    setVertexBufferWhole: setVertexBuffer,
    setVertexBufferSized: setVertexBuffer,
    setScissorRect: pass('setScissorRect'),
    setViewport: pass('setViewport'),
    endRenderPass: pass('end'),
    finish: enc('finish'),
    submit: queue('submit'),
    destroyQuerySet: bindPrototypeMethod(webGpu?.GPUQuerySet, 'destroy'),
    computePipelineBindGroupLayout: bindPrototypeMethod(
      webGpu?.GPUComputePipeline,
      'getBindGroupLayout',
    ),
    createRenderBundleEncoder: dev('createRenderBundleEncoder'),
    importExternalTexture: dev('importExternalTexture'),
    setStencilReference: pass('setStencilReference'),
    beginOcclusionQuery: pass('beginOcclusionQuery'),
    endOcclusionQuery: pass('endOcclusionQuery'),
    executeBundles: pass('executeBundles'),
    pushDebugGroup: pass('pushDebugGroup'),
    popDebugGroup: pass('popDebugGroup'),
    insertDebugMarker: pass('insertDebugMarker'),
    computePushDebugGroup: comp('pushDebugGroup'),
    computePopDebugGroup: comp('popDebugGroup'),
    computeInsertDebugMarker: comp('insertDebugMarker'),
    encoderPushDebugGroup: enc('pushDebugGroup'),
    encoderPopDebugGroup: enc('popDebugGroup'),
    encoderInsertDebugMarker: enc('insertDebugMarker'),
    bundleSetPipeline: bundle('setPipeline'),
    bundleSetBindGroup: bundle('setBindGroup'),
    bundleSetIndexBufferWhole: bundleSetIndexBuffer,
    bundleSetIndexBufferSized: bundleSetIndexBuffer,
    bundleSetVertexBufferWhole: bundleSetVertexBuffer,
    bundleSetVertexBufferSized: bundleSetVertexBuffer,
    bundleDraw: bundle('draw'),
    bundleDrawIndexed: bundle('drawIndexed'),
    bundleDrawIndirect: bundle('drawIndirect'),
    bundleDrawIndexedIndirect: bundle('drawIndexedIndirect'),
    bundlePushDebugGroup: bundle('pushDebugGroup'),
    bundlePopDebugGroup: bundle('popDebugGroup'),
    bundleInsertDebugMarker: bundle('insertDebugMarker'),
    bundleFinish: bundle('finish'),
    closeExternalSource(source: unknown) {
      if (typeof source === 'object' && source !== null) {
        const close: unknown = Reflect.get(source, 'close')
        if (typeof close === 'function') Reflect.apply(close, source, [])
      }
    },
    adapterInfoSnapshot(device: GPUDevice) {
      const limits: Record<string, number> = {}
      for (const name in device.limits) {
        const value: unknown = Reflect.get(device.limits, name)
        if (typeof value === 'number') limits[name] = value
      }
      const info: Record<string, string | number | boolean> = {}
      const adapterInfo = device.adapterInfo
      for (const name in adapterInfo) {
        const value: unknown = Reflect.get(adapterInfo, name)
        if (
          typeof value === 'string' ||
          typeof value === 'number' ||
          typeof value === 'boolean'
        ) {
          info[name] = value
        }
      }
      return JSON.stringify({
        features: [...device.features],
        limits,
        info,
      })
    },
  }
  let trimTimer: ReturnType<typeof setTimeout> | undefined
  return {
    imports: { peachWebGpu: imports },
    trimTextures(active = true) {
      clearTimeout(trimTimer)
      trimTimer = undefined
      collector?.cancelPending()
      if (!active) return
      textures.release()
      if (collector) {
        trimTimer = setTimeout(() => {
          trimTimer = undefined
          collector.collectPending()
        }, 0)
      }
    },
    initialize(exports: WebAssembly.Exports, synchronous = false) {
      const {
        memory: wasmMemory,
        peach_webgpu_bootstrap,
        peach_webgpu_resolve_future,
        peach_webgpu_reject_future,
      } = exports
      if (
        !(wasmMemory instanceof WebAssembly.Memory) ||
        typeof peach_webgpu_bootstrap !== 'function' ||
        (!synchronous &&
          (typeof peach_webgpu_resolve_future !== 'function' ||
            typeof peach_webgpu_reject_future !== 'function'))
      )
        throw new Error('missing direct WebGPU exports')
      cache.memory = wasmMemory
      cache.resolveFuture =
        typeof peach_webgpu_resolve_future === 'function'
          ? peach_webgpu_resolve_future
          : undefined
      cache.rejectFuture =
        typeof peach_webgpu_reject_future === 'function'
          ? peach_webgpu_reject_future
          : undefined
      cache.heap = new Uint8Array(wasmMemory.buffer)
      cache.words = new Uint32Array(wasmMemory.buffer)
      peach_webgpu_bootstrap()
    },
  }
}
