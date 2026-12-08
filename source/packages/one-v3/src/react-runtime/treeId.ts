export type TreeId = { bits: number; length: number; overflow: string }

export const rootTreeId: TreeId = { bits: 0, length: 0, overflow: '' }

export function childTreeId(parent: TreeId, width: number, index: number): TreeId {
  const added = 32 - Math.clz32(width)
  let { bits, length, overflow } = parent
  // react's server moves complete base-32 digits out of the bitfield at 30 bits.
  if (length + added > 30) {
    const shift = length - (length % 5)
    overflow = (bits & ((1 << shift) - 1)).toString(32) + overflow
    bits >>>= shift
    length -= shift
  }
  return { bits: bits | ((index + 1) << length), length: length + added, overflow }
}
