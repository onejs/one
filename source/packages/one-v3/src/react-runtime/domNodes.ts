// a portal can reach into the document of a frame, whose nodes are instances of that window's classes
type Tags = HTMLElementTagNameMap

function nodeType(node: unknown) {
  return typeof node === 'object' && node !== null && 'nodeType' in node
    ? node.nodeType
    : undefined
}

export const isElement = (node: unknown): node is Element => nodeType(node) === 1
export const isText = (node: unknown): node is Text => nodeType(node) === 3
export const isDocument = (node: unknown): node is Document => nodeType(node) === 9
export const isFragment = (node: unknown): node is DocumentFragment =>
  nodeType(node) === 11

export function isTag<Tag extends keyof Tags>(
  node: unknown,
  tag: Tag,
): node is Tags[Tag] {
  return (
    isElement(node) &&
    node.localName === tag &&
    node.namespaceURI === 'http://www.w3.org/1999/xhtml'
  )
}

export const isStyled = (node: unknown): node is HTMLElement | SVGElement =>
  isElement(node) && 'style' in node && 'focus' in node
