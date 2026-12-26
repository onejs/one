// instruction fields mirror query_condition.h and occupy 16 little-endian bytes
export enum QueryFeature {
  Unknown,
  False,
  True,
  Not,
  And,
  Or,
  Width,
  Height,
  InlineSize,
  BlockSize,
  AspectRatio,
  Orientation,
  Resolution,
  ColorScheme,
  ReducedMotion,
  Hover,
  Pointer,
  AnyHover,
  AnyPointer,
  Contrast,
  Style,
}
export enum QueryComparison {
  Boolean,
  Equal,
  Less,
  LessEqual,
  Greater,
  GreaterEqual,
}
export enum QueryUnit {
  Number,
  Em,
  Rem,
}
export enum QueryDomain {
  Media,
  Container,
}

export type QueryInstruction = {
  feature: QueryFeature
  comparison: QueryComparison
  unit: QueryUnit
  atom: number
  value: number
}

export function instruction(
  feature: QueryFeature,
  comparison = QueryComparison.Boolean,
  value = 0,
  unit = QueryUnit.Number,
  atom = 0,
): QueryInstruction {
  return { feature, comparison, unit, atom, value }
}

const preferences = new Map([
  [
    'orientation',
    { feature: QueryFeature.Orientation, values: ['landscape', 'portrait'] },
  ],
  [
    'prefers-color-scheme',
    { feature: QueryFeature.ColorScheme, values: ['light', 'dark'] },
  ],
  [
    'prefers-reduced-motion',
    { feature: QueryFeature.ReducedMotion, values: ['no-preference', 'reduce'] },
  ],
  ['hover', { feature: QueryFeature.Hover, values: ['none', 'hover'] }],
  ['any-hover', { feature: QueryFeature.AnyHover, values: ['none', 'hover'] }],
  ['pointer', { feature: QueryFeature.Pointer, values: ['none', 'coarse', 'fine'] }],
  [
    'any-pointer',
    { feature: QueryFeature.AnyPointer, values: ['none', 'coarse', 'fine'] },
  ],
  [
    'prefers-contrast',
    {
      feature: QueryFeature.Contrast,
      values: ['no-preference', 'more', 'less', 'custom'],
    },
  ],
])

export function preferenceQuery(name: string, value: string | undefined) {
  const preference = preferences.get(name)
  if (!preference) return
  if (value === undefined) return instruction(preference.feature)
  const ordinal = preference.values.indexOf(value)
  if (ordinal >= 0) return instruction(preference.feature, QueryComparison.Equal, ordinal)
}

function writeCSSQueryInstruction(view: DataView, offset: number, op: QueryInstruction) {
  view.setUint8(offset, op.feature)
  view.setUint8(offset + 1, op.comparison)
  view.setUint8(offset + 2, op.unit)
  view.setUint8(offset + 3, 0)
  view.setUint32(offset + 4, op.atom, true)
  view.setFloat64(offset + 8, op.value, true)
}

export type CSSRuleQuery = {
  domain: QueryDomain.Media | QueryDomain.Container
  parent: number
  name: number
  code: readonly QueryInstruction[]
}

export function encodeCSSQueries(programs: readonly CSSRuleQuery[]): Uint8Array {
  const bytes = new Uint8Array(
    4 + programs.reduce((size, program) => size + 16 * (1 + program.code.length), 0),
  )
  const view = new DataView(bytes.buffer)
  view.setUint32(0, programs.length, true)
  let offset = 4
  for (const { domain, parent, name, code } of programs) {
    view.setUint32(offset, domain, true)
    view.setUint32(offset + 4, parent, true)
    view.setUint32(offset + 8, name, true)
    view.setUint32(offset + 12, code.length, true)
    offset += 16
    for (const op of code) {
      writeCSSQueryInstruction(view, offset, op)
      offset += 16
    }
  }
  return bytes
}
