import { utf8 } from '@one/runtime/web/client'

const BASE64_ALPHABET = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'

const BASE64_LOOKUP = new Int16Array(128).fill(-1)
for (let i = 0; i < BASE64_ALPHABET.length; i++) {
  BASE64_LOOKUP[BASE64_ALPHABET.charCodeAt(i)] = i
}

function encodeBase64(input: string): string {
  const str = String(input)
  let out = ''
  for (let i = 0; i < str.length; i += 3) {
    const c1 = str.charCodeAt(i)
    const c2 = i + 1 < str.length ? str.charCodeAt(i + 1) : 0
    const c3 = i + 2 < str.length ? str.charCodeAt(i + 2) : 0
    if (c1 > 0xff || c2 > 0xff || c3 > 0xff) {
      throw new DOMException(
        'The string to be encoded contains characters outside of the Latin1 range.',
        'InvalidCharacterError',
      )
    }
    const triple = (c1 << 16) | (c2 << 8) | c3
    out += BASE64_ALPHABET[(triple >> 18) & 0x3f]
    out += BASE64_ALPHABET[(triple >> 12) & 0x3f]
    out += i + 1 < str.length ? BASE64_ALPHABET[(triple >> 6) & 0x3f] : '='
    out += i + 2 < str.length ? BASE64_ALPHABET[triple & 0x3f] : '='
  }
  return out
}

function decodeBase64(input: string): string {
  const cleaned = String(input).replace(/[\t\n\f\r ]+/g, '')
  let length = cleaned.length
  if (length % 4 === 0) {
    if (cleaned.endsWith('==')) length -= 2
    else if (cleaned.endsWith('=')) length -= 1
  }
  if (length % 4 === 1) {
    throw new DOMException(
      'The string to be decoded is not correctly encoded.',
      'InvalidCharacterError',
    )
  }
  let out = ''
  let buffer = 0
  let bits = 0
  for (let i = 0; i < length; i++) {
    const code = cleaned.charCodeAt(i)
    const value = code < 128 ? BASE64_LOOKUP[code]! : -1
    if (value === -1) {
      throw new DOMException(
        'The string to be decoded is not correctly encoded.',
        'InvalidCharacterError',
      )
    }
    buffer = (buffer << 6) | value
    bits += 6
    if (bits >= 8) {
      bits -= 8
      out += String.fromCharCode((buffer >> bits) & 0xff)
    }
  }
  return out
}

if (typeof globalThis.btoa !== 'function') {
  Object.assign(globalThis, { btoa: encodeBase64 })
}
if (typeof globalThis.atob !== 'function') {
  Object.assign(globalThis, { atob: decodeBase64 })
}

export class NativeTextEncoder {
  readonly encoding = 'utf-8'
  get [Symbol.toStringTag]() {
    return 'TextEncoder'
  }
  encode(input = ''): Uint8Array {
    return utf8(String(input))
  }
  encodeInto(input: string, destination: Uint8Array): TextEncoderEncodeIntoResult {
    let read = 0,
      written = 0
    for (const character of String(input)) {
      const bytes = utf8(character)
      if (written + bytes.length > destination.length) break
      destination.set(bytes, written)
      read += character.length
      written += bytes.length
    }
    return { read, written }
  }
}

if (typeof globalThis.TextEncoder !== 'function')
  Object.assign(globalThis, { TextEncoder: NativeTextEncoder })
