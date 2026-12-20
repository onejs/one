// the XML an Android module and the platform's resources are written in:
// elements, single- or double-quoted attributes, CDATA and text, with comments and
// declarations skipped. markup outside that (a doctype, a malformed
// tag or an unknown entity) is rejected with its file, never skipped.

export interface XmlElement {
  name: string
  attributes: Record<string, string>
  children: XmlElement[]
  text: string
}

const ENTITIES: Record<string, string> = {
  quot: '"',
  apos: "'",
  amp: '&',
  lt: '<',
  gt: '>',
}

const SPECIAL = /<!--[\s\S]*?-->|<\?[\s\S]*?\?>|<!\[CDATA\[([\s\S]*?)\]\]>/y
const TAG = /<(\/?)([\w:.-]+)((?:\s+[\w:.-]+\s*=\s*(?:"[^"]*"|'[^']*'))*)\s*(\/?)>/y
const ATTRIBUTE = /([\w:.-]+)\s*=\s*(?:"([^"]*)"|'([^']*)')/g

export function decodeXmlText(value: string, file: string): string {
  return value.replace(/&(#x[0-9a-fA-F]+|#\d+|\w+);/g, (_match, entity: string) => {
    if (entity.startsWith('#x')) {
      const code = Number.parseInt(entity.slice(2), 16)
      if (!(code >= 1 && code <= 0x10ffff) || (code >= 0xd800 && code <= 0xdfff))
        throw new Error(`${file}: invalid character reference &${entity};`)
      return String.fromCodePoint(code)
    }
    if (entity.startsWith('#')) {
      const code = Number.parseInt(entity.slice(1), 10)
      if (!(code >= 1 && code <= 0x10ffff) || (code >= 0xd800 && code <= 0xdfff))
        throw new Error(`${file}: invalid character reference &${entity};`)
      return String.fromCodePoint(code)
    }
    if (!Object.hasOwn(ENTITIES, entity))
      throw new Error(`${file}: unknown entity &${entity};`)
    return ENTITIES[entity]!
  })
}

export function parseXml(body: string, file: string): XmlElement {
  const root: XmlElement = {
    name: '#document',
    attributes: Object.create(null),
    children: [],
    text: '',
  }
  const stack = [root]
  let index = 0
  while (index < body.length) {
    const open = body.indexOf('<', index)
    const content = body.slice(index, open === -1 ? body.length : open)
    const parent = stack.at(-1)
    if (parent && content.trim()) parent.text += decodeXmlText(content, file)
    if (open === -1) break
    SPECIAL.lastIndex = open
    const special = SPECIAL.exec(body)
    if (special) {
      if (special[1] && parent) parent.text += special[1]
      index = SPECIAL.lastIndex
      continue
    }
    TAG.lastIndex = open
    const match = TAG.exec(body)
    if (!match)
      throw new Error(`${file}: unreadable markup at ${body.slice(open, open + 40)}`)
    index = TAG.lastIndex
    const [, closing, name, rawAttributes, selfClosing] = match
    if (!name) continue
    if (closing) {
      if (selfClosing || rawAttributes?.trim())
        throw new Error(`${file}: malformed closing tag </${name}>`)
      const element = stack.pop()
      if (element?.name !== name)
        throw new Error(`${file}: </${name}> closes <${element?.name}>`)
      continue
    }
    const attributes: Record<string, string> = Object.create(null)
    for (const [, key, double, single] of (rawAttributes ?? '').matchAll(ATTRIBUTE))
      if (key) attributes[key] = decodeXmlText(double ?? single ?? '', file)
    const element: XmlElement = { name, attributes, children: [], text: '' }
    stack.at(-1)?.children.push(element)
    if (!selfClosing) stack.push(element)
  }
  if (stack.length !== 1)
    throw new Error(`${file}: <${stack.at(-1)?.name}> is never closed`)
  return root
}
