// a node or recognizer handle as a javascript number: the slot in the low 32
// bits, the generation (below 2^21, peach_core.h) above
export const HANDLE_HIGH = 0x100000000
export const HANDLE_GENERATIONS = 1 << 21

export const handleLow = (handle: number) => handle >>> 0
export const handleHigh = (handle: number) => (handle / HANDLE_HIGH) >>> 0
export const handleOf = (low: number, high: number) => low + high * HANDLE_HIGH

export function readHandle(view: DataView, at: number) {
  return view.getUint32(at, true) + view.getUint32(at + 4, true) * HANDLE_HIGH
}

export function writeHandle(view: DataView, at: number, handle: number) {
  view.setUint32(at, handle >>> 0, true)
  view.setUint32(at + 4, (handle / HANDLE_HIGH) >>> 0, true)
}
