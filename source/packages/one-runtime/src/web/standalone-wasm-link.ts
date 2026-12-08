import {
  linkWasmCore,
  type FetchImageBlob,
  type Painter,
  type WasmAbi,
} from '@one/runtime/web/wasm-core'
import { decodeNativeText } from '@one/runtime/web/wasm-memory'
import { wasiClockTime } from './wasi-clock'

// a core instantiated from its own wasm (the closure and light links)
export function createWasmCore<P extends Painter>(
  wasm: BufferSource | WebAssembly.Module,
  painter: (abi: WasmAbi) => P,
  instantiate: (
    module: WebAssembly.Module,
    imports: WebAssembly.Imports,
  ) => Promise<WebAssembly.Instance> = WebAssembly.instantiate,
  fetchImageBlob?: FetchImageBlob,
) {
  return linkWasmCore(
    async (env) => {
      const module =
        wasm instanceof WebAssembly.Module ? wasm : await WebAssembly.compile(wasm)
      let memory: WebAssembly.Memory | undefined
      const view = () => new DataView(memory!.buffer)
      const badFileDescriptor = () => 8
      const instance = await instantiate(module, {
        env: { ...env, emscripten_notify_memory_growth() {} },
        wasi_snapshot_preview1: {
          clock_time_get(clock: number, _precision: bigint, result: number) {
            return wasiClockTime(view(), clock, result)
          },
          fd_write(fd: number, vectors: number, count: number, written: number) {
            if (fd !== 1 && fd !== 2) return 8
            const output = view()
            const bytes = new Uint8Array(output.buffer)
            let text = ''
            let size = 0
            for (let index = 0; index < count; index++) {
              const pointer = output.getUint32(vectors + index * 8, true)
              const length = output.getUint32(vectors + index * 8 + 4, true)
              text += decodeNativeText(bytes.subarray(pointer, pointer + length))
              size += length
            }
            output.setUint32(written, size, true)
            ;(fd === 2 ? console.error : console.log)(text)
            return 0
          },
          fd_close: badFileDescriptor,
          fd_seek: badFileDescriptor,
          fd_read: badFileDescriptor,
          fd_pread: badFileDescriptor,
          environ_sizes_get(entries: number, size: number) {
            view().setUint32(entries, 0, true)
            view().setUint32(size, 0, true)
            return 0
          },
          environ_get: () => 0,
          proc_exit(status: number) {
            throw new Error(`core exit ${status}`)
          },
        },
      })
      const raw = instance.exports
      if (!(raw.memory instanceof WebAssembly.Memory))
        throw new Error('core exports no memory')
      memory = raw.memory
      if (typeof raw._initialize === 'function') raw._initialize()
      return {
        buffer: () => memory!.buffer,
        exportOf(name) {
          const fn = raw[name]
          return typeof fn === 'function' ? (...args) => fn(...args) : undefined
        },
      }
    },
    painter,
    fetchImageBlob,
  )
}
