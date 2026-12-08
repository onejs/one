import type { WasmAbi } from '@one/runtime/core/web/wasm-runtime'

// the packed rgba of a CSS color through the engine's own parser (web/pack_ops.cpp), or
// null when it does not parse
export function packCssColor(abi: WasmAbi, value: string) {
  const bytes = new TextEncoder().encode(value)
  const color = abi.withBytes(bytes, (pointer) =>
    abi.int('peach_web_pack_css_color', pointer, bytes.length),
  )
  return color === -1 ? null : color
}
