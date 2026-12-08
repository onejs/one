import { utf8 } from '../../web/client'
import { CssRecords } from './css-records'
import type { ReactElement } from 'react'

export const staticTemplateTags = new Set([
  'article',
  'aside',
  'b',
  'div',
  'em',
  'footer',
  'h1',
  'h2',
  'h3',
  'h4',
  'h5',
  'h6',
  'header',
  'i',
  'li',
  'main',
  'ol',
  'p',
  'section',
  'span',
  'strong',
  'ul',
])

export type StaticTemplateNode = {
  parent: number
  tag: string
  props?: Record<string, string | number | boolean | object> & {
    id?: string
    className?: string
    style?: object
  }
  text?: string
}

export function encodeStaticTemplate(nodes: readonly StaticTemplateNode[]) {
  const css = new CssRecords()
  const parts = nodes.map(({ parent, tag, props, text }) => {
    const element = css.elementBytes(tag, props ?? {})!.slice()
    const content = text === undefined ? undefined : utf8(text)
    return { parent, element, content }
  })
  const bytes = new Uint8Array(
    parts.reduce(
      (size, { element, content }) => size + 12 + element.length + (content?.length ?? 0),
      0,
    ),
  )
  const view = new DataView(bytes.buffer)
  let offset = 0
  for (const { parent, element, content } of parts) {
    view.setUint32(offset, parent, true)
    view.setUint32(offset + 4, element.length, true)
    view.setUint32(offset + 8, content?.length ?? 0xffffffff, true)
    offset += 12
    bytes.set(element, offset)
    offset += element.length
    if (content) {
      bytes.set(content, offset)
      offset += content.length
    }
  }
  return bytes
}

export function readStaticTemplate(bytes: Uint8Array, count: number) {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  const nodes: { parent: number; css: Uint8Array; text?: Uint8Array }[] = []
  let offset = 0
  for (let index = 0; index < count; index++) {
    const parent = view.getUint32(offset, true)
    const cssLength = view.getUint32(offset + 4, true)
    const textLength = view.getUint32(offset + 8, true)
    offset += 12
    const end = offset + cssLength + (textLength === 0xffffffff ? 0 : textLength)
    if (
      cssLength < 4 ||
      end > bytes.length ||
      (index ? !parent || parent > index : parent !== 0)
    )
      throw new Error('invalid static template node')
    nodes.push({
      parent,
      css: bytes.subarray(offset, offset + cssLength),
      text:
        textLength === 0xffffffff ? undefined : bytes.subarray(offset + cssLength, end),
    })
    offset = end
  }
  if (!count || offset !== bytes.length) throw new Error('invalid static template')
  return nodes
}

type StaticTemplate = {
  encoded: string
  count: number
  textSlots: readonly number[]
  bytes?: Uint8Array
}
export const staticTemplates = new WeakMap<object, StaticTemplate>()

export function defineStaticTemplate(
  encoded: string,
  count: number,
  textSlots: readonly number[],
): StaticTemplate {
  return { encoded, count, textSlots }
}

export function staticTemplateBytes(template: StaticTemplate) {
  return (template.bytes ??= Uint8Array.from(atob(template.encoded), (byte) =>
    byte.charCodeAt(0),
  ))
}

export function registerStaticTemplate<T extends ReactElement<object>>(
  element: T,
  template: StaticTemplate,
): T {
  staticTemplates.set(element.props, template)
  return element
}

export function memoizeStaticTemplate<T extends ReactElement<object>>(
  create: () => T,
  template: StaticTemplate,
) {
  let element: T | undefined
  return () => (element ??= registerStaticTemplate(create(), template))
}
