import { initWasm, Resvg, type InitInput } from '@resvg/resvg-wasm'

let ready: Promise<void> | undefined

export async function prepareSvgRenderer(load: () => InitInput | Promise<InitInput>) {
  await (ready ??= initWasm(load()))
  return Resvg
}
