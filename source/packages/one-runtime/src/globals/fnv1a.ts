// 32-bit and 64-bit fnv-1a hashes, unsigned. stable non-cryptographic keys
// shared across packages, processes, wire formats, shards and asset buckets.

export function fnv1a32(value: string): number {
  let hash = 0x811c9dc5
  for (let i = 0; i < value.length; i++) {
    hash ^= value.charCodeAt(i)
    hash = Math.imul(hash, 0x01000193)
  }
  return hash >>> 0
}

export function fnv1a32Bytes(bytes: Uint8Array): number {
  let hash = 0x811c9dc5
  for (let i = 0; i < bytes.length; i++) {
    hash ^= bytes[i]!
    hash = Math.imul(hash, 0x01000193)
  }
  return hash >>> 0
}

export function fnv1a64(value: string): bigint {
  let hash = 0xcbf29ce484222325n
  for (let i = 0; i < value.length; i++) {
    hash ^= BigInt(value.charCodeAt(i))
    hash = BigInt.asUintN(64, hash * 0x100000001b3n)
  }
  return hash
}

export function fnv1a64Bytes(bytes: Uint8Array): bigint {
  let hash = 0xcbf29ce484222325n
  for (let i = 0; i < bytes.length; i++) {
    hash ^= BigInt(bytes[i]!)
    hash = BigInt.asUintN(64, hash * 0x100000001b3n)
  }
  return hash
}
