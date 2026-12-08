import { NativeZoomSourceInteraction } from '@one/runtime/ios/native-zoom'
import { ZoomPresentation } from './layer'
import { useZoomSource, type ZoomSourceProps } from './registry'

// uikit finds the child's own view by id when a screen pushed with that zoom id
// opens or closes; in-place presentations measure the same view
export function ZoomSource({ id, children }: ZoomSourceProps) {
  return (
    <NativeZoomSourceInteraction identifier={id}>
      {useZoomSource(id, children)}
    </NativeZoomSourceInteraction>
  )
}

export const Zoom = Object.freeze({ Source: ZoomSource, Presentation: ZoomPresentation })
