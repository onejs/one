import type { WebGpuEnums } from '@one/runtime/globals/browser-webgpu/direct-webgpu'

const tables = [
  'address mode',
  'blend factor',
  'blend operation',
  'buffer binding type',
  'buffer map state',
  'compare function',
  'component swizzle',
  'cull mode',
  'error filter',
  'feature name',
  'filter mode',
  'front face',
  'index format',
  'load op',
  'mipmap filter mode',
  'primitive topology',
  'query type',
  'sampler binding type',
  'stencil operation',
  'storage texture access',
  'store op',
  'texture aspect',
  'texture dimension',
  'texture format',
  'texture sample type',
  'texture view dimension',
  'vertex format',
  'vertex step mode',
]

interface DawnEnumValue {
  readonly value: number
  readonly name: string
  readonly tags?: readonly string[]
  readonly jsrepr?: string
}

function isObjectRecord(value: unknown): value is Record<string, unknown> {
  return value !== null && typeof value === 'object' && !Array.isArray(value)
}

function parseDawnEnumValues(entry: unknown, table: string): DawnEnumValue[] {
  if (
    !isObjectRecord(entry) ||
    entry.category !== 'enum' ||
    !Array.isArray(entry.values)
  ) {
    throw new Error(`invalid Dawn enum table ${table}`)
  }
  return entry.values.map((raw) => {
    if (!isObjectRecord(raw)) throw new Error(`invalid Dawn enum value in ${table}`)
    const { value, name, tags, jsrepr } = raw
    if (typeof value !== 'number' || !Number.isInteger(value) || value < 0) {
      throw new Error(`invalid Dawn enum index in ${table}`)
    }
    if (typeof name !== 'string' || name.length === 0) {
      throw new Error(`invalid Dawn enum name in ${table}`)
    }
    if (
      tags !== undefined &&
      (!Array.isArray(tags) || tags.some((tag) => typeof tag !== 'string'))
    ) {
      throw new Error(`invalid Dawn enum tags in ${table}.${name}`)
    }
    if (jsrepr !== undefined && typeof jsrepr !== 'string') {
      throw new Error(`invalid Dawn enum jsrepr in ${table}.${name}`)
    }
    return {
      value,
      name,
      tags: Array.isArray(tags) ? tags.map(String) : undefined,
      jsrepr,
    }
  })
}

// dawn.json is pinned with the generated C headers. only the browser enum
// data is needed here; the emdawnwebgpu JavaScript library is not a build input.
export function browserWebGpuEnums(source: unknown): WebGpuEnums {
  if (!isObjectRecord(source)) throw new Error('expected Dawn API JSON object')
  return Object.fromEntries(
    tables.map((table) => {
      const entries: [number, string][] = []
      for (const { value, name, tags, jsrepr } of parseDawnEnumValues(
        source[table],
        table,
      )) {
        const browser = tags?.includes('emscripten') ?? false
        if ((tags?.length && !browser) || jsrepr === 'undefined') continue
        const index = value + (browser ? (tags?.includes('dawn') ? 0x50000 : 0x40000) : 0)
        const text =
          jsrepr === undefined
            ? name
                .toLowerCase()
                .replace(/([^\d]) /g, '$1-')
                .replaceAll(' ', '')
            : /^'([^']+)'$/.exec(jsrepr)?.[1]
        if (!text) throw new Error(`invalid browser form for WebGPU ${table} ${name}`)
        entries.push([index, text])
      }
      return [table, Object.fromEntries(entries)]
    }),
  )
}
