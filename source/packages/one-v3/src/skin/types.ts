import type { HapticImpact } from '../platform/haptics/types'
import type { SpringConfig } from '../platform/valueContract'

// a skin is plain data, so a bundle can carry one with no code. values take the
// part's state by name: `default`, `dark` or `light` for the active color
// scheme, the pointer and focus states, any state the part publishes as a data
// attribute (`checked`, `dragging`), `name=value` for a valued one, and `a:b`
// for both at once.

export type SkinState = string
export type StateValue<T> = T | { default?: T; [state: SkinState]: T | undefined }
export type CSSValue = string | number

export type Point = readonly [x: number, y: number]
export type Edges = readonly [top: number, right: number, bottom: number, left: number]

export type SkinSheet = {
  src: string
  width: number
  height: number
  // pixel art defaults to nearest-neighbor; high-DPI renders opt into smooth filtering
  rendering?: 'pixelated' | 'auto'
}

// a frame of a sheet per state, drawn as the box's background at its own size
export type Sprite = { sheet: StateValue<string>; size: Point; at: StateValue<Point> }

// a frame picked from a row, column or 2D grid of frames by a numeric or
// boolean state value: volume, balance, a knob, a needle, a toggle throw.
// `value` names the state key; an array state (a slider's values) uses its
// first entry, a boolean maps false/true to 0/1, and min and max default to
// the state's own. a `magnitude` strip follows the distance from zero, as a
// centered balance does. set `columns` to wrap frames across rows.
export type Strip = {
  sheet: StateValue<string>
  at: Point
  size: Point
  step: Point
  count: number
  columns?: number
  value: string
  min?: number
  max?: number
  magnitude?: boolean
}

// a 9-slice border image from a whole sheet
export type Frame = {
  sheet: StateValue<string>
  slice: Edges
  width?: Edges
  repeat?: 'stretch' | 'round' | 'space' | 'repeat'
  fill?: boolean
}

export type Anchor =
  | 'fill'
  | 'top-left'
  | 'top'
  | 'top-right'
  | 'right'
  | 'bottom-right'
  | 'bottom'
  | 'bottom-left'
  | 'left'
  | 'center'

export type SkinStyle = { [property: string]: StateValue<CSSValue> | undefined }

export type SkinStateBinding = { state: string; equals?: string | number | boolean }

export type ShaderLayer = {
  source: string
  animated?: boolean
  effect?: boolean
  uniforms?: Record<string, number | SkinStateBinding>
}

export type Layer = {
  slot: 'underlay' | 'overlay'
  anchor?: Anchor
  offset?: Point
  size?: Point
  style?: SkinStyle
  sprite?: Sprite
  frame?: Frame
  shader?: ShaderLayer
}

export type MotionProfile = { kind: 'snap' } | ({ kind: 'spring' } & SpringConfig)

export type SkinSound = { src: string; volume?: number }
// a tap on the platform's haptic engine; hosts without one skip it
export type SkinHaptic = 'selection' | HapticImpact
export type SkinCue =
  | { on: SkinStateBinding; sound: string; haptic?: SkinHaptic }
  | { on: SkinStateBinding; sound?: undefined; haptic: SkinHaptic }
export type CompiledSkinCue = {
  on: SkinStateBinding
  sound?: SkinSound
  haptic?: SkinHaptic
}

export type SkinPart = {
  style?: SkinStyle
  sprite?: Sprite
  strip?: Strip
  frame?: Frame
  layers?: readonly Layer[]
  motion?: string
  cues?: readonly SkinCue[]
  // clips painting and pointer input together
  shape?: string
}

// glyphs cut from a sheet in rows of equal cells, as classic `text.bmp` and
// `numbers.bmp` are; a repeated character draws from its last cell, and one
// missing from the rows draws as `fallback`
export type BitmapFont = {
  sheet: string
  size: Point
  rows: readonly string[]
  origin?: Point
  caseless?: boolean
  fallback?: string
}

export type SkinDefinition = {
  name: string
  // `theme` is an app's default look: its rules sit beneath the app's own
  // styles, so any `style()` on a part wins. `skin` (the default) restyles over
  // the app's styles, as a swapped-in skin should.
  layer?: 'theme' | 'skin'
  // whether a role on a control the platform draws (an iOS switch, slider,
  // toggle or progress bar) replaces the system control with the skin's CSS
  // parts. a theme keeps system controls unless it asks for `drawn`.
  controls?: 'native' | 'drawn'
  // pixels per sheet pixel; whole numbers keep pixel art crisp
  scale?: number
  sheets?: Record<string, SkinSheet>
  fonts?: Record<string, BitmapFont>
  motion?: Record<string, MotionProfile>
  sounds?: Record<string, SkinSound>
  parts: Record<string, SkinPart>
}

export type Skin = Omit<SkinDefinition, 'fonts'> & {
  id: string
  css: string
  roles: ReadonlyMap<string, SkinRole>
  fonts: ReadonlyMap<string, SkinFont>
}

export type SkinFont = { className: string; glyph: (character: string) => number }

export type SkinRole = {
  className: string
  underlays: readonly SkinLayer[]
  overlays: readonly SkinLayer[]
  strip?: Strip
  motion?: MotionProfile
  cues?: readonly CompiledSkinCue[]
}

export type SkinLayer = { className: string; shader?: ShaderLayer }
