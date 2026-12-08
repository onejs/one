import { style, type StyleEntry } from './client'

// internal canvas projection metadata composed into a One node's authored style
// (one_surface.cpp -> paintNodeFacts / canvasNodeProps for walk.cpp and hit_test.cpp)
export type CanvasRole = 'none' | 'camera' | 'anchor' | 'sprites'

export type CanvasStyleProps = {
  role?: CanvasRole
  minZoom?: number
  captionLift?: number
  rimShadowZoom?: number
  outlineWidth?: number
  outlineRadius?: number
  outlineMaxRadius?: number
  labelWidth?: number
  labelClearance?: number
}

const NUMERIC_FIELDS = [
  ['minZoom', '_canvasMinZoom'],
  ['captionLift', '_canvasCaptionLift'],
  ['rimShadowZoom', '_canvasRimShadowZoom'],
  ['outlineWidth', '_canvasOutlineWidth'],
  ['outlineRadius', '_canvasOutlineRadius'],
  ['outlineMaxRadius', '_canvasOutlineMaxRadius'],
  ['labelWidth', '_canvasLabelWidth'],
  ['labelClearance', '_canvasLabelClearance'],
] as const

export function canvasStyleEntries(props: CanvasStyleProps): StyleEntry[] {
  const entries: StyleEntry[] = []
  if (props.role !== undefined) {
    entries.push(
      props.role === 'none'
        ? style.unset('_canvasRole')
        : style.ordinal('_canvasRole', props.role),
    )
  }
  for (const [propKey, fieldKey] of NUMERIC_FIELDS) {
    const value = props[propKey]
    if (value !== undefined && Number.isFinite(value)) {
      entries.push(style.number(fieldKey, value))
    } else if (propKey in props) {
      entries.push(style.unset(fieldKey))
    }
  }
  return entries
}
