import type { VectorRecord } from '@one/runtime/core/vector/recordContract'
import type { SvgNode, SvgViewport } from '@one/runtime/core/vector/svgContentContract'
declare global {
  function __peachValue(
    op: 'svgContent',
    viewport: SvgViewport,
    nodes: SvgNode[],
  ): VectorRecord | string
}

export function svgContent(viewport: SvgViewport, nodes: SvgNode[]): VectorRecord {
  const record = __peachValue('svgContent', viewport, nodes)
  if (typeof record === 'string') {
    if (record === 'invalid base64 image')
      throw new DOMException(record, 'InvalidCharacterError')
    throw new Error(record)
  }
  return record
}
