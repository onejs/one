import {
  registerNativeRuleBuckets,
  scheduleNativeStylesheetUpdate,
} from '@one/runtime/one/native-stylesheets'
import type { StyleSlot } from './types'

export const prefix = 'one-style-'

const rules = new Map<number, string>()
const inserted = new Set<string>()

function publish() {
  registerNativeRuleBuckets(
    prefix,
    [...rules].sort(([a], [b]) => a - b),
  )
}

export function insert(list: Iterable<StyleSlot>) {
  let changed = false
  for (const { className, rule, bucket } of list) {
    if (bucket === undefined) continue
    if (inserted.has(className)) continue
    inserted.add(className)
    rules.set(bucket, (rules.get(bucket) ?? '') + rule)
    changed = true
  }
  if (changed) scheduleNativeStylesheetUpdate(publish)
}
