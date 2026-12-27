export type DOMDeclaration = readonly [string, unknown]

export const attributeOperators: readonly string[] = [
  '',
  '=',
  '~=',
  '|=',
  '^=',
  '$=',
  '*=',
]

export const pseudoStates = [
  'hover',
  'active',
  'focus',
  'focus-visible',
  'focus-within',
  'disabled',
  'enabled',
  'checked',
  'open',
  'required',
  'optional',
  'read-only',
  'read-write',
  'link',
  'any-link',
  'indeterminate',
  'placeholder-shown',
  'popover-open',
  'modal',
] as const

export const enum Section {
  Atoms = 1,
  Tokens,
  Declarations,
  Blocks,
  Instructions,
  Selectors,
  SelectorLists,
  Layers,
  Rules,
  Conditions,
  Programs,
  Keyframes,
  Frames,
  Properties,
  Supports,
  SupportsGuards,
  FontFaces,
  FontData,
}

export const enum SelectorOp {
  Tag = 1,
  Class,
  Id,
  Attribute,
  State,
  Root,
  Empty,
  Edges,
  Nth,
  Logical,
  Parent,
  Ancestor,
  Previous,
  Preceding,
  Has,
  PseudoElement,
  Scope,
  Child,
  Descendant,
  Next,
  Following,
  Lang,
}

export const enum GeneratedPseudo {
  Before = 1,
  After,
  Marker,
  Placeholder,
  Selection,
  FirstLetter,
  SliderThumb,
  SliderTrack,
}

export const PCSS_MAGIC = 0x53534350
export const PCSS_VERSION = 1

export const enum TokenKind {
  Ident = 1,
  Function,
  Hash,
  String,
  Url,
  Delim,
  Number,
  Percentage,
  Dimension,
  Whitespace,
  Comma,
  Colon,
  Semicolon,
  OpenSquare,
  CloseSquare,
  OpenRound,
  CloseRound,
  OpenCurly,
  CloseCurly,
  AtKeyword,
  UnicodeRange,
  Bad,
}

export const enum DeclarationFlag {
  Important = 1,
  Substitution = 2,
  Relative = 4,
  Appearance = 8,
  CurrentColor = 16,
}

export const CUSTOM_PROPERTY = 0xffff
