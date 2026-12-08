// wasm32 addresses cross the javascript boundary as signed i32 values.
// normalize the address before adding offsets or constructing a memory view.
export function wasmPointer(pointer: number): number {
  return pointer >>> 0
}

let utf8: TextDecoder | undefined

export function decodeNativeText(
  bytes: Uint8Array,
  decoder = (utf8 ??= new TextDecoder()),
): string {
  return decoder.decode(bytes.buffer instanceof ArrayBuffer ? bytes : bytes.slice())
}
