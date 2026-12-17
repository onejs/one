// Adds compile-time JS functions to augment the CanvasKit interface.
// The Graphite WebGPU path owns submission through plain C exports (no embind).
if (ENVIRONMENT_IS_PTHREAD) {
  const clocks = {
    monotonicNow: performance.now.bind(performance),
    realtimeNow: Date.now,
  };
  Module['peachWebGpu'] = new Proxy(clocks, {
    get: (target, name) => target[name] ?? (() => {
      throw new Error(`CanvasKit pthread cannot call WebGPU import ${String(name)}`);
    }),
  });
}

(function(CanvasKit){
    CanvasKit.webgpu = true;

    // knownRuntimeEffects is the SkRuntimeEffect address of each known effect
    CanvasKit.MakeGraphiteDeviceContext = function(device, knownRuntimeEffects) {
      if (!device || !device.queue || !Array.isArray(knownRuntimeEffects) ||
          !knownRuntimeEffects.length) {
        return null;
      }

      const textureBindGroupCacheCapacity = 1024;
      const effects = CanvasKit._malloc(knownRuntimeEffects.length * 4);
      let ptr = 0;
      try {
        new Uint32Array(
            CanvasKit.HEAPU8.buffer, effects, knownRuntimeEffects.length
        ).set(knownRuntimeEffects);
        const deviceHandle = CanvasKit.WebGPU.importJsDevice(device);
        const queueHandle = CanvasKit.WebGPU.importJsQueue(device.queue);
        ptr = CanvasKit._peach_ck_graphite_make_device_context(
            deviceHandle, queueHandle, effects,
            knownRuntimeEffects.length, textureBindGroupCacheCapacity);
      } finally {
        CanvasKit._free(effects);
      }
      if (!ptr) {
        return null;
      }

      let deleted = false;
      function withPipelineBytes(bytes, call) {
        if (!bytes || !bytes.length) {
          return 0;
        }
        const pointer = CanvasKit._malloc(bytes.length);
        try {
          CanvasKit.HEAPU8.set(bytes, pointer);
          return call(pointer, bytes.length);
        } finally {
          CanvasKit._free(pointer);
        }
      }

      const context = {
        ptr: ptr,
        _device: device,
        _queue: device.queue,
        isDeleted: function() {
          return deleted;
        },
        markDeviceLost: function() {
          if (!deleted) {
            CanvasKit._peach_ck_graphite_mark_device_lost(ptr);
          }
        },
        checkAsyncWorkCompletion: function() {
          return deleted ? true : Boolean(CanvasKit._peach_ck_graphite_check_async_work(ptr));
        },
        beginProfileMeasurement: function() {
          if (!deleted) {
            CanvasKit._peach_ck_graphite_begin_profile(ptr);
          }
        },
        finishProfileMeasurement: function() {
          if (deleted) {
            return {
              submissionGpuLatencyMaxMicros: 0,
              submissionRetireLagMaxMicros: 0,
              submissionDepthMax: 0,
            };
          }
          const result = CanvasKit._peach_ck_graphite_finish_profile(ptr);
          const values = new Float64Array(CanvasKit.HEAPU8.buffer, result, 3);
          return {
            submissionGpuLatencyMaxMicros: values[0],
            submissionRetireLagMaxMicros: values[1],
            submissionDepthMax: values[2],
          };
        },
        precompilePipelines: function(bytes) {
          if (deleted) return 0;
          return withPipelineBytes(bytes, function(pointer, length) {
            return CanvasKit._peach_ck_graphite_precompile_pipelines(ptr, pointer, length);
          });
        },
        warmPipelines: function(bytes) {
          if (deleted) return -1;
          return withPipelineBytes(bytes, function(pointer, length) {
            return CanvasKit._peach_ck_graphite_warm_pipelines(ptr, pointer, length);
          });
        },
        capturePipelineBlobs: function() {
          if (deleted) return new Uint8Array(0);
          const result = CanvasKit._peach_ck_graphite_capture_pipeline_blobs(ptr);
          const values = new Float64Array(CanvasKit.HEAPU8.buffer, result, 2);
          const addr = values[0];
          const len = values[1];
          return CanvasKit.HEAPU8.slice(addr, addr + len);
        },
        residencyReport: function() {
          if (deleted) return {};
          const result = CanvasKit._peach_ck_graphite_residency_report(ptr);
          const values = new Float64Array(CanvasKit.HEAPU8.buffer, result, 2);
          const addr = values[0];
          const len = values[1];
          const text = new TextDecoder().decode(CanvasKit.HEAPU8.slice(addr, addr + len));
          return JSON.parse(text);
        },
        getStats: function() {
          if (deleted) return {};
          const fieldsPtr = CanvasKit._peach_ck_graphite_stats_fields();
          let end = fieldsPtr;
          while (CanvasKit.HEAPU8[end] !== 0) end++;
          const names = new TextDecoder()
            .decode(CanvasKit.HEAPU8.slice(fieldsPtr, end))
            .split('\n')
            .filter(Boolean);
          const valuesPtr = CanvasKit._peach_ck_graphite_read_stats(ptr);
          const values = new Float64Array(CanvasKit.HEAPU8.buffer, valuesPtr, names.length);
          const stats = {};
          for (let i = 0; i < names.length; i++) {
            const name = names[i];
            stats[name] =
              name === 'replayInstrumentationEnabled' ||
              name === 'deviceLost' ||
              name === 'sameDeviceVerified' ||
              name === 'sameQueueVerified'
                ? values[i] === 1
                : values[i];
          }
          return stats;
        },
        delete: function() {
          if (!deleted) {
            deleted = true;
            CanvasKit._peach_ck_graphite_destroy(ptr);
          }
        },
      };

      if (device.lost && typeof device.lost.then === 'function') {
        const markLost = function() {
          context.markDeviceLost();
        };
        device.lost.then(markLost, markLost);
      }

      return context;
    };

    // onRelease of a texture image runs exactly once, when graphite no longer
    // uses the texture: no image, picture, recording or command buffer in
    // flight can sample it. a call that returns null has already run it.
    CanvasKit['textureImageReleases'] = new Map();
}(Module));
