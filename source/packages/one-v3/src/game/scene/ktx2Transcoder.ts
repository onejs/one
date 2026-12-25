import url from './ktx2.wasm?url'
import type { Transcode } from './ktx2'

let loading: ReturnType<typeof load> | undefined

async function load() {
  const quiet = () => 0
  const { instance } = await WebAssembly.instantiateStreaming(fetch(url), {
    env: { emscripten_notify_memory_growth: quiet },
    wasi_snapshot_preview1: { fd_write: quiet, fd_close: quiet, fd_seek: quiet },
  })
  const {
    memory,
    _initialize: initialize,
    malloc,
    free,
    ktx2_open: open,
    ktx2_level: level,
    ktx2_close: close,
  } = instance.exports
  if (
    !(memory instanceof WebAssembly.Memory) ||
    typeof initialize !== 'function' ||
    typeof malloc !== 'function' ||
    typeof free !== 'function' ||
    typeof open !== 'function' ||
    typeof level !== 'function' ||
    typeof close !== 'function'
  )
    throw new Error('the KTX2 converter is damaged')
  initialize()
  return { memory, malloc, free, open, level, close }
}

export const transcode: Transcode = async (bytes, astc) => {
  const wasm = await (loading ??= load().catch((error) => {
    loading = undefined
    throw error
  }))
  const input = wasm.malloc(bytes.length)
  new Uint8Array(wasm.memory.buffer, input).set(bytes)
  try {
    const head = wasm.open(input, bytes.length)
    if (!head) return null
    const [width = 0, height = 0, count = 0, faces = 0] = new Uint32Array(
      wasm.memory.buffer,
      head,
      4,
    )
    const levels = Array.from({ length: count }, (_, level) => {
      const blocks =
        Math.ceil((width >> level || 1) / 4) * Math.ceil((height >> level || 1) / 4)
      const size = blocks * 16
      const out = wasm.malloc(size * faces)
      try {
        for (let face = 0; face < faces; face++)
          if (!wasm.level(level, face, astc, out + face * size, blocks))
            throw new Error('a KTX2 file holds damaged Basis Universal data')
        return new Uint8Array(wasm.memory.buffer, out, size * faces).slice()
      } finally {
        wasm.free(out)
      }
    })
    return { width, height, faces, levels }
  } finally {
    wasm.close()
    wasm.free(input)
  }
}
