import { enumLists, fields, fingerprint } from './schema.generated'
import { styleFieldId } from './style-field-hash'
import type { STYLE_SCHEMA } from './style-schema'

export type StyleKey = keyof typeof STYLE_SCHEMA

const fieldIds = new Map<string, number>()
const fieldKeys = new Map<number, string>()
for (const key of fields.split(' ')) {
  const id = styleFieldId(key)
  fieldIds.set(key, id)
  fieldKeys.set(id, key)
}

const members = new Map<string, string[]>()
for (const [key, values] of Object.entries(enumLists)) members.set(key, values.split('|'))

export function styleField(key: string): number {
  const id = fieldIds.get(key)
  if (id === undefined) throw new Error(`unknown style key ${key}`)
  return id
}

export function styleKeyOf(field: number): StyleKey | undefined {
  const key = fieldKeys.get(field)
  return key !== undefined && isStyleKey(key) ? key : undefined
}

export function isStyleKey(key: string): key is StyleKey {
  return fieldIds.has(key)
}

export function enumMembers(key: StyleKey): readonly string[] {
  return members.get(key) ?? []
}

export function enumOrdinal(key: StyleKey, member: string): number {
  const ordinal = enumMembers(key).indexOf(member)
  if (ordinal < 0) throw new Error(`${member} is not a ${key} member`)
  return ordinal
}

export async function styleSchemaFingerprint(): Promise<number> {
  return fingerprint
}
