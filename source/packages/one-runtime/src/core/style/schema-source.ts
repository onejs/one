import { STYLE_SCHEMA } from './style-schema'
import type { StyleKey } from './schema'

export type NativeStyle = { [Key in StyleKey]?: unknown }

export const STYLE_ENTRIES = Object.entries(STYLE_SCHEMA).filter(
  (entry): entry is [StyleKey, (typeof STYLE_SCHEMA)[StyleKey]] =>
    Object.hasOwn(STYLE_SCHEMA, entry[0]),
)
