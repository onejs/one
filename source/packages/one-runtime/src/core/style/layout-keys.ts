// the style schema keys the layout half of a style record carries, in record
// order, with the units each takes: `number` a plain number, `ordinal` an enum
// member, `dimension` a length or auto that defaults to auto, `bound` a length,
// `length` a length, `margin` a length or auto. the C core reads this table as
// the generated layout_keys.inc; the light web reads it directly.
export type LayoutKind =
  | 'number'
  | 'ordinal'
  | 'dimension'
  | 'bound'
  | 'length'
  | 'margin'

const edges = (prefix: string) =>
  [
    '',
    'Top',
    'Right',
    'Bottom',
    'Left',
    'Horizontal',
    'Vertical',
    'Start',
    'End',
    'Inline',
    'InlineStart',
    'InlineEnd',
    'Block',
    'BlockStart',
    'BlockEnd',
  ].map((edge) => prefix + edge)

export const LAYOUT_KEYS: ReadonlyArray<readonly [string, LayoutKind]> = [
  ['flex', 'number'],
  ...(
    [
      'direction',
      'flexDirection',
      'alignItems',
      'alignContent',
      'justifyContent',
      'alignSelf',
      'flexWrap',
    ] as const
  ).map((key) => [key, 'ordinal'] as const),
  ['flexGrow', 'number'],
  ['flexShrink', 'number'],
  ['flexBasis', 'dimension'],
  ['gap', 'length'],
  ['rowGap', 'length'],
  ['columnGap', 'length'],
  ['width', 'dimension'],
  ['height', 'dimension'],
  ['minWidth', 'bound'],
  ['minHeight', 'bound'],
  ['maxWidth', 'bound'],
  ['maxHeight', 'bound'],
  ...edges('padding').map((key) => [key, 'length'] as const),
  ...edges('margin').map((key) => [key, 'margin'] as const),
  ['position', 'ordinal'],
  ...[
    'top',
    'right',
    'bottom',
    'left',
    'start',
    'end',
    'inset',
    'insetInline',
    'insetBlock',
    'insetInlineStart',
    'insetInlineEnd',
    'insetBlockStart',
    'insetBlockEnd',
  ].map((key) => [key, 'length'] as const),
  ...[
    'borderWidth',
    'borderTopWidth',
    'borderRightWidth',
    'borderBottomWidth',
    'borderLeftWidth',
  ].map((key) => [key, 'number'] as const),
  ['overflow', 'ordinal'],
  ['display', 'ordinal'],
  ['aspectRatio', 'number'],
  ['boxSizing', 'ordinal'],
  ['float', 'ordinal'],
  ['clear', 'ordinal'],
  ['overflowX', 'ordinal'],
  ['overflowY', 'ordinal'],
]

export const LAYOUT_LENGTH_KEYS = new Set(
  LAYOUT_KEYS.filter(([, kind]) => kind !== 'number' && kind !== 'ordinal').map(
    ([key]) => key,
  ),
)
