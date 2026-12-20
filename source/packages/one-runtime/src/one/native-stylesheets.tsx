import { createElement, useState, useSyncExternalStore, type ReactNode } from 'react'
import { sameRecord } from '../ios/container-record'

type RuleBuckets = readonly (readonly [number, string])[]
export type NativeStylesheet = {
  key: string
  source: string | Uint8Array
  completeRules?: boolean
  bucket?: number
}

const stylesheets = new Map<string, readonly NativeStylesheet[]>()
const listeners = new Set<() => void>()
const hostListeners = new Set<() => void>()
const pendingUpdates = new Set<() => void>()
let snapshot: readonly NativeStylesheet[] = []
const emptyRegistry: NativeStylesheet = { key: '\0', source: '' }
const noopSubscribe = () => () => {}

export function subscribeNativeStylesheets(listener: () => void) {
  hostListeners.add(listener)
  return () => hostListeners.delete(listener)
}

export function scheduleNativeStylesheetUpdate(update: () => void) {
  // native css consumes pending rules in the host commit, including after a render yields.
  if (!pendingUpdates.size && (!hostListeners.size || listeners.size))
    queueMicrotask(flushNativeStylesheetUpdates)
  pendingUpdates.add(update)
}

export function flushNativeStylesheetUpdates() {
  if (!pendingUpdates.size) return
  const updates = [...pendingUpdates]
  pendingUpdates.clear()
  for (const update of updates) update()
}

function decodeSource(raw: string, format: 'css' | 'pcss'): string | Uint8Array {
  if (format !== 'pcss') return raw
  if (typeof Buffer !== 'undefined') {
    const bytes = Buffer.from(raw, 'base64')
    return new Uint8Array(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  }
  const decoded = atob(raw)
  return Uint8Array.from(decoded, (ch) => ch.charCodeAt(0))
}

function sameSource(a: string | Uint8Array | undefined, b: string | Uint8Array) {
  return typeof b === 'string' ? a === b : a instanceof Uint8Array && sameRecord(a, b)
}

let hostUpdatePending = false
function notifyHosts() {
  hostUpdatePending = false
  for (const listener of hostListeners) listener()
}

function emit() {
  snapshot = [...stylesheets.values()]
    .flat()
    .sort((a, b) => (a.bucket ?? -1) - (b.bucket ?? -1))
  // commits read the snapshot directly. let a module graph register all its sheets
  // before asking idle hosts to restyle the mounted tree.
  if (hostListeners.size && !hostUpdatePending) {
    hostUpdatePending = true
    queueMicrotask(notifyHosts)
  }
  for (const listener of listeners) listener()
}

export function registerNativeStylesheet(
  id: string,
  raw: string,
  format: 'css' | 'pcss',
) {
  const source = decodeSource(raw, format)
  if (sameSource(stylesheets.get(id)?.[0]?.source, source)) return
  stylesheets.set(id, [{ key: '\0' + id, source }])
  emit()
}

export function registerNativeRuleBuckets(
  id: string,
  buckets: RuleBuckets,
  format: 'css' | 'pcss' = 'css',
) {
  const previous = stylesheets.get(id)
  const byKey = new Map(previous?.map((sheet) => [sheet.key, sheet]))
  const sheets = buckets.map(([bucket, raw]) => {
    const key = bucket + '\0' + id
    const source = decodeSource(raw, format)
    const before = byKey.get(key)
    return before?.completeRules &&
      before.bucket === bucket &&
      sameSource(before.source, source)
      ? before
      : { key, source, completeRules: true, bucket }
  })
  if (previous?.length === sheets.length && sheets.every((s, i) => s === previous[i]))
    return
  stylesheets.set(id, sheets)
  emit()
}

function subscribe(listener: () => void) {
  listeners.add(listener)
  return () => listeners.delete(listener)
}

export function getNativeStylesheets() {
  return snapshot
}

function Stylesheets() {
  // nativeCSS hosts sync registered sheets directly into core commits; subscribing
  // here would tear concurrent transitions and force extra root commits on first-seen styles.
  const [staticReader] = useState(() => {
    if (!hostListeners.size) return null
    const initial = getNativeStylesheets()
    return () => initial
  })
  const sheets = useSyncExternalStore(
    staticReader ? noopSubscribe : subscribe,
    staticReader ?? getNativeStylesheets,
    getNativeStylesheets,
  )
  return (sheets.length ? sheets : [emptyRegistry]).map((sheet) =>
    createElement(
      'style',
      { key: sheet.key, peachStylesheet: sheet },
      typeof sheet.source === 'string' ? sheet.source : undefined,
    ),
  )
}

export function withNativeStylesheets(app: ReactNode) {
  return (
    <>
      <Stylesheets />
      {app}
    </>
  )
}
