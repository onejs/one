import { vectorSvg } from '../vector/dom'
import { polylineVectorRecord } from '../vector/polyline'
import type { PolylineProps } from '@one/runtime/web/coreContract'

export function polylineSvg(line: PolylineProps): SVGSVGElement {
  const svg = vectorSvg(polylineVectorRecord(line))
  svg.style.overflow = 'visible'
  const path = svg.querySelector('path')
  if (path && (line.trimStart || line.trimEnd !== 1)) {
    path.setAttribute('pathLength', '1')
    path.setAttribute('stroke-dasharray', `${line.trimEnd - line.trimStart} 2`)
    path.setAttribute('stroke-dashoffset', String(-line.trimStart))
  }
  return svg
}
