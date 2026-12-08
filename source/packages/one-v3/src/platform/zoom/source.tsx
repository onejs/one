import { ZoomPresentation } from './layer'
import { useZoomSource, type ZoomSourceProps } from './registry'

export type { ZoomSourceProps }

// the view a zoomed screen or presentation grows out of and shrinks back into. a
// screen opens from it with `push(href, { zoom: id })` or `<Link zoom={id}>`,
// in-place content with `<Zoom.Presentation source={id}>`.
export function ZoomSource({ id, children }: ZoomSourceProps) {
  return useZoomSource(id, children)
}

export const Zoom = Object.freeze({ Source: ZoomSource, Presentation: ZoomPresentation })
