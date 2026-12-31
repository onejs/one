import type { StyleSlot } from './types'

export const prefix = 'one-style-'

// the client keeps one style element per bucket in bucket order, adopting the
// ones the server rendered (react writes their classes into data-href)
const sheets = new Map<number, HTMLStyleElement>()
const inserted = new Set<string>()
let adopted = false

function bucketOf(element: HTMLStyleElement) {
  return parseInt(element.dataset.precedence?.slice(prefix.length) ?? '', 36)
}

function adopt() {
  adopted = true
  for (const element of document.head.querySelectorAll<HTMLStyleElement>(
    `style[data-precedence^="${prefix}"]`,
  )) {
    sheets.set(bucketOf(element), element)
    for (const name of element.dataset.href?.split(' ') ?? []) inserted.add(name)
  }
}

function sheetFor(bucket: number) {
  const known = sheets.get(bucket)
  if (known) return known
  const element = document.createElement('style')
  element.dataset.precedence = `${prefix}${bucket.toString(36)}`
  let before: HTMLStyleElement | undefined
  let after: HTMLStyleElement | undefined
  for (const [other, sheet] of sheets) {
    if (other > bucket && (!before || other < bucketOf(before))) before = sheet
    if (other < bucket && (!after || other > bucketOf(after))) after = sheet
  }
  if (before) before.before(element)
  else if (after) after.after(element)
  else document.head.append(element)
  sheets.set(bucket, element)
  return element
}

export function insert(list: Iterable<StyleSlot>) {
  // one test's headless document has no stylesheets of its own
  if (!document.head) return
  for (const { className, rule, bucket } of list) {
    if (bucket === undefined) continue
    if (!adopted) adopt()
    if (inserted.has(className)) continue
    inserted.add(className)
    const sheet = sheetFor(bucket).sheet
    sheet?.insertRule(rule, sheet.cssRules.length)
  }
}
