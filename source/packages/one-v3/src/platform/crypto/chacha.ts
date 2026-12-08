// rfc 8439 and draft-irtf-cfrg-xchacha define the ietf and extended-nonce layouts.
function rotl(word: number, bits: number) {
  return (word << bits) | (word >>> (32 - bits))
}

function quarter(state: Uint32Array, a: number, b: number, c: number, d: number) {
  state[a] += state[b]
  state[d] = rotl(state[d] ^ state[a], 16)
  state[c] += state[d]
  state[b] = rotl(state[b] ^ state[c], 12)
  state[a] += state[b]
  state[d] = rotl(state[d] ^ state[a], 8)
  state[c] += state[d]
  state[b] = rotl(state[b] ^ state[c], 7)
}

function rounds(state: Uint32Array) {
  for (let i = 0; i < 10; i++) {
    quarter(state, 0, 4, 8, 12)
    quarter(state, 1, 5, 9, 13)
    quarter(state, 2, 6, 10, 14)
    quarter(state, 3, 7, 11, 15)
    quarter(state, 0, 5, 10, 15)
    quarter(state, 1, 6, 11, 12)
    quarter(state, 2, 7, 8, 13)
    quarter(state, 3, 4, 9, 14)
  }
}

function initialState(key: Uint8Array<ArrayBuffer>, nonce: Uint8Array<ArrayBuffer>) {
  const state = new Uint32Array(16)
  state.set([0x61707865, 0x3320646e, 0x79622d32, 0x6b206574])
  const keyBytes = new DataView(key.buffer, key.byteOffset, key.byteLength)
  for (let i = 0; i < 8; i++) state[4 + i] = keyBytes.getUint32(i * 4, true)
  const nonceBytes = new DataView(nonce.buffer, nonce.byteOffset, nonce.byteLength)
  if (nonce.length === 24) {
    const extended = state.slice()
    for (let i = 0; i < 4; i++) extended[12 + i] = nonceBytes.getUint32(i * 4, true)
    rounds(extended)
    state.set(extended.subarray(0, 4), 4)
    state.set(extended.subarray(12, 16), 8)
    extended.fill(0)
    state[14] = nonceBytes.getUint32(16, true)
    state[15] = nonceBytes.getUint32(20, true)
  } else {
    for (let i = 0; i < 3; i++) state[13 + i] = nonceBytes.getUint32(i * 4, true)
  }
  return state
}

function streamBlock(state: Uint32Array, work: Uint32Array, output: DataView) {
  work.set(state)
  rounds(work)
  for (let i = 0; i < 16; i++) output.setUint32(i * 4, work[i] + state[i], true)
  state[12]++
}

const limbBase = 8192
const limbMask = limbBase - 1

function limb(bytes: Uint8Array, index: number) {
  const bit = index * 13
  const byte = bit >>> 3
  const word = bytes[byte] | (bytes[byte + 1] << 8) | (bytes[byte + 2] << 16)
  return (word >>> (bit & 7)) & limbMask
}

function authenticate(key: Uint8Array, aad: Uint8Array, ciphertext: Uint8Array) {
  const clamped = key.slice(0, 16)
  for (const i of [3, 7, 11, 15]) clamped[i] &= 15
  for (const i of [4, 8, 12]) clamped[i] &= 252
  const r = new Uint16Array(10)
  const h = new Uint16Array(10)
  const sums = new Float64Array(10)
  for (let i = 0; i < 10; i++) r[i] = limb(clamped, i)
  clamped.fill(0)

  // ten 13-bit limbs keep the dot products exact in a javascript number.
  function block(bytes: Uint8Array) {
    for (let i = 0; i < 10; i++) h[i] += limb(bytes, i)
    h[9] += 1 << 11
    for (let i = 0; i < 10; i++) {
      let sum = 0
      for (let j = 0; j <= i; j++) sum += h[j] * r[i - j]
      for (let j = i + 1; j < 10; j++) sum += h[j] * r[i + 10 - j] * 5
      sums[i] = sum
    }
    let carry = 0
    for (let i = 0; i < 10; i++) {
      const sum = sums[i] + carry
      carry = Math.floor(sum / limbBase)
      h[i] = sum & limbMask
    }
    const low = h[0] + carry * 5
    h[0] = low & limbMask
    h[1] += Math.floor(low / limbBase)
  }

  const padded = new Uint8Array(16)
  for (const bytes of [aad, ciphertext]) {
    let at = 0
    for (; at + 16 <= bytes.length; at += 16) block(bytes.subarray(at, at + 16))
    if (at < bytes.length) {
      padded.fill(0)
      padded.set(bytes.subarray(at))
      block(padded)
    }
  }
  const lengths = new DataView(padded.buffer)
  lengths.setUint32(0, aad.length, true)
  lengths.setUint32(4, Math.floor(aad.length / 2 ** 32), true)
  lengths.setUint32(8, ciphertext.length, true)
  lengths.setUint32(12, Math.floor(ciphertext.length / 2 ** 32), true)
  block(padded)

  // carry once around the modulus, then select h or h + 5 - 2^130.
  let carry = 0
  for (let i = 1; i < 10; i++) {
    const sum = h[i] + carry
    h[i] = sum & limbMask
    carry = sum >>> 13
  }
  const low = h[0] + carry * 5
  h[0] = low & limbMask
  h[1] += low >>> 13
  carry = 5
  for (let i = 0; i < 10; i++) {
    const sum = h[i] + carry
    sums[i] = sum & limbMask
    carry = sum >>> 13
  }
  const mask = -carry
  for (let i = 0; i < 10; i++) h[i] = (h[i] & ~mask) | (sums[i] & mask)

  const tag = new Uint8Array(16)
  carry = 0
  for (let i = 0; i < 16; i++) {
    const bit = i * 8
    const index = Math.floor(bit / 13)
    const word = (h[index] | (h[index + 1] << 13)) >>> (bit % 13)
    const sum = (word & 255) + key[16 + i] + carry
    tag[i] = sum
    carry = sum >>> 8
  }
  r.fill(0)
  h.fill(0)
  sums.fill(0)
  return tag
}

export function chacha(
  seal: boolean,
  key: Uint8Array<ArrayBuffer>,
  nonce: Uint8Array<ArrayBuffer>,
  data: Uint8Array<ArrayBuffer>,
  additionalData: Uint8Array<ArrayBuffer>,
) {
  const state = initialState(key, nonce)
  const work = new Uint32Array(16)
  const stream = new Uint8Array(64)
  const streamView = new DataView(stream.buffer)
  const ciphertextSize = seal ? data.length : data.length - 16
  const ciphertext = data.subarray(0, ciphertextSize)
  streamBlock(state, work, streamView)
  const macKey = stream.slice(0, 32)
  try {
    if (!seal) {
      const expected = authenticate(macKey, additionalData, ciphertext)
      let difference = 0
      for (let i = 0; i < 16; i++) difference |= expected[i] ^ data[ciphertextSize + i]
      expected.fill(0)
      if (difference) throw new Error('Crypto: ChaCha20-Poly1305 authentication failed')
    }
    const output = new Uint8Array(ciphertextSize + (seal ? 16 : 0))
    for (let at = 0; at < ciphertextSize; at += stream.length) {
      streamBlock(state, work, streamView)
      const length = Math.min(stream.length, ciphertextSize - at)
      for (let i = 0; i < length; i++) output[at + i] = data[at + i] ^ stream[i]
    }
    if (seal) {
      const tag = authenticate(macKey, additionalData, output.subarray(0, ciphertextSize))
      output.set(tag, ciphertextSize)
      tag.fill(0)
    }
    return output
  } finally {
    state.fill(0)
    work.fill(0)
    stream.fill(0)
    macKey.fill(0)
  }
}
