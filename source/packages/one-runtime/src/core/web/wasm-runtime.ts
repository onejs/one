import type { PeachCore } from '../../web/coreContract'

// the module's calls and memory, for a painter extension
export type WasmAbi = {
  core: number
  scratch: number
  bytes(): Uint8Array
  view(): DataView
  call(name: string, ...args: (number | bigint)[]): number | bigint
  int(name: string, ...args: (number | bigint)[]): number
  // calls name and throws PeachError on a failing status
  ok(name: string, ...args: (number | bigint)[]): void
  withBytes<T>(data: Uint8Array, body: (pointer: number) => T): T
}

export type WasmHtmlImports = {
  peach_web_focus(pointer: number): void
  peach_web_key(target: bigint, pointer: number): number
  peach_web_activate(target: bigint): void
  peach_web_close(target: bigint): void
  peach_web_text(
    target: bigint,
    before: number,
    kind: number,
    pointer: number,
    length: number,
  ): number
}

type WasmRuntime = WasmAbi & {
  withTransfer<T>(size: number, body: (pointer: number) => T): T
  hasExport(name: string): boolean
  setHtmlImports(imports: WasmHtmlImports): void
}

const runtimes = new WeakMap<PeachCore, WasmRuntime>()

export function registerWasmRuntime(core: PeachCore, runtime: WasmRuntime) {
  runtimes.set(core, runtime)
}

export function findWasmRuntime(core: PeachCore) {
  return runtimes.get(core)
}

export function wasmRuntime(core: PeachCore) {
  const runtime = findWasmRuntime(core)
  if (!runtime) throw new Error('expected a Wasm core')
  return runtime
}
