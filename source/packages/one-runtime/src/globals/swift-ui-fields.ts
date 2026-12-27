// the fields of One's SwiftUI controls as their container records carry them
// (ios/swift-ui-record.ts writes them, and
// build/one-swift-ui-controls.ts generates the native readers from the same lists)

// an array of records writes each record's fields with their names, as the Fabric
// struct's NSDictionary rows One's views take
export type SwiftUIPropType =
  | 'string'
  | 'boolean'
  | 'number'
  | 'color'
  | 'strings'
  | 'records'
export type SwiftUIProp = readonly [name: string, type: SwiftUIPropType]
export type SwiftUIControlLayout = {
  fill: boolean
  commands: readonly string[]
  props: readonly SwiftUIProp[]
}

// a json import types each component's props as the union of every component's
type SchemaFields = Readonly<Record<string, { type: string } | undefined>>
type Schema = {
  components: readonly {
    name: string
    layout: { kind: string }
    props: SchemaFields
    commands?: object
  }[]
}
const propTypes: Readonly<Record<string, SwiftUIPropType>> = {
  string: 'string',
  boolean: 'boolean',
  Int32: 'number',
  Double: 'number',
  ColorValue: 'color',
  'ReadonlyArray<string>': 'strings',
}

// a schema component's props in schema order, as its generated reader reads them
function swiftUIProps(component: { name: string; props: SchemaFields }) {
  return Object.entries(component.props).flatMap(([name, prop]): SwiftUIProp[] => {
    if (!prop) return []
    const { type } = prop
    const known =
      propTypes[type] ?? (/^ReadonlyArray<\w+>$/.test(type) ? 'records' : undefined)
    if (!known) throw new Error(`${component.name}.${name}: no record layout for ${type}`)
    return [[name, known]]
  })
}

const split: readonly SwiftUIProp[] = [
  ...[
    'splitRatio',
    'splitMinHorizontal',
    'splitIdealHorizontal',
    'splitMaxHorizontal',
    'splitMinVertical',
    'splitIdealVertical',
    'splitMaxVertical',
    'splitMinWidth',
    'splitIdealWidth',
    'splitMaxWidth',
    'splitMinHeight',
    'splitIdealHeight',
    'splitMaxHeight',
  ].map((name) => [name, 'number'] as const),
  ['splitFixedHorizontal', 'boolean'],
  ['splitFixedVertical', 'boolean'],
  ['overlayEdge', 'string'],
]

// One's Fabric components outside its SwiftUI schema that the host places itself
const swiftUIHostedProps: Readonly<Record<string, readonly SwiftUIProp[]>> = {
  OneNativeArrangementView: [
    ['arrangementViewStyle', 'string'],
    ['splitAxes', 'string'],
    ['overlayAxes', 'string'],
    ...split,
  ],
  OneNativeArrangementSlot: [['placement', 'string'], ...split],
  OneNativeUIKitHost: [['viewId', 'number']],
  OneNativeContent: [
    ['contentId', 'number'],
    ['sourceId', 'number'],
    ['item', 'number'],
    ['height', 'number'],
    ['estimatedHeight', 'number'],
  ],
  OneNativeSystemSwitch: [
    ['value', 'boolean'],
    ['acknowledged', 'number'],
    ['revision', 'number'],
    ['label', 'string'],
    ['hidesLabel', 'boolean'],
    ['disabled', 'boolean'],
    ['hint', 'string'],
    ['tint', 'color'],
    ['checkbox', 'boolean'],
  ],
  OneNativeSystemRadio: [
    ['value', 'boolean'],
    ['label', 'string'],
    ['hint', 'string'],
    ['disabled', 'boolean'],
    ['tint', 'color'],
  ],
  OneNativeSystemSlider: [
    ['value', 'number'],
    ['acknowledgedEvent', 'number'],
    ['revision', 'number'],
    ['minimum', 'number'],
    ['maximum', 'number'],
    ['step', 'number'],
    ['ticks', 'boolean'],
    ['label', 'string'],
    ['hint', 'string'],
    ['disabled', 'boolean'],
    ['tint', 'color'],
    ['hidesTrack', 'boolean'],
    ['drawsThumb', 'boolean'],
    ['thumbWidth', 'number'],
    ['thumbHeight', 'number'],
    ['thumbRadiusX', 'number'],
    ['thumbRadiusY', 'number'],
    ['thumbBorderWidth', 'number'],
    ['thumbColor', 'color'],
    ['thumbBorderColor', 'color'],
    ['thumbOpacity', 'number'],
  ],
  OneNativeSystemDatePicker: [
    ['value', 'number'],
    ['acknowledgedEvent', 'number'],
    ['revision', 'number'],
    ['minimum', 'number'],
    ['maximum', 'number'],
    ['components', 'string'],
    ['label', 'string'],
    ['hint', 'string'],
    ['disabled', 'boolean'],
  ],
  OneNativeSystemColorPicker: [
    ['value', 'string'],
    ['acknowledgedEvent', 'number'],
    ['revision', 'number'],
    ['label', 'string'],
    ['hint', 'string'],
    ['disabled', 'boolean'],
  ],
  PeachSystemDialog: [
    ['value', 'boolean'],
    ['acknowledgedEvent', 'number'],
    ['revision', 'number'],
    ['title', 'string'],
    ['message', 'string'],
    ['asSheet', 'boolean'],
    ['actions', 'records'],
  ],
}

// every control's layout from One's schema, for a host that answers from the schema
export function swiftUISchemaLayouts(schema: Schema) {
  const layouts: Record<string, SwiftUIControlLayout> = {}
  for (const component of schema.components)
    layouts[component.name] = {
      fill: component.layout.kind === 'fill',
      commands: Object.keys(component.commands ?? {}),
      props: swiftUIProps(component),
    }
  for (const [name, props] of Object.entries(swiftUIHostedProps))
    layouts[name] = { fill: false, commands: [], props }
  return layouts
}

// One's swiftStyle as its OneNativeStyleDictionary.h converts it, in that order
export const swiftStyleFields = [
  ['fontSize', 'number'],
  ['fontWeight', 'string'],
  ['fontDesign', 'string'],
  ['textStyle', 'string'],
  ['foregroundStyle', 'color'],
  ['tint', 'color'],
  ['background', 'color'],
  ['padding', 'number'],
  ['paddingTop', 'number'],
  ['paddingLeading', 'number'],
  ['paddingBottom', 'number'],
  ['paddingTrailing', 'number'],
  ['width', 'number'],
  ['height', 'number'],
  ['minWidth', 'number'],
  ['idealWidth', 'number'],
  ['maxWidth', 'number'],
  ['minHeight', 'number'],
  ['idealHeight', 'number'],
  ['maxHeight', 'number'],
  ['cornerRadius', 'number'],
  ['opacity', 'number'],
  ['borderColor', 'color'],
  ['borderWidth', 'number'],
  ['glassEffect', 'string'],
  ['glassEffectInteractive', 'boolean'],
  ['glassEffectTint', 'color'],
  ['glassEffectShape', 'string'],
  ['material', 'string'],
  ['sdkModifiers', 'string'],
] as const satisfies readonly (readonly [
  string,
  'number' | 'string' | 'color' | 'boolean',
])[]
