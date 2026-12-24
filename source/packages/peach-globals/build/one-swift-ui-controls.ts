import { existsSync, readFileSync } from 'node:fs'
import { basename, dirname, join } from 'node:path'
import {
  swiftStyleFields,
  swiftUISchemaLayouts,
  type SwiftUIProp,
} from '@one/runtime/globals/swift-ui-fields'
import {
  arrayBindings,
  componentViews,
  configuration,
  eventBindings,
  parts,
  statements,
  type Fields,
} from './one-swift-control-source'

// the direct host calls these classes from Objective-C, outside the Swift dependency graph
export const hostControlSwiftSources = {
  'PeachAlertPresentation.swift': 'PeachSystemDialogView',
  'PeachLeafMeasure.swift': 'PeachLeafMeasure',
  'PeachMenuRecord.swift': 'PeachMenuRecord',
  'PeachPopoverPresentation.swift': 'PeachPopoverController',
  'PeachZoomTransition.swift': 'PeachZoomTransition',
}

// controls the core hosts through its own UIKit or container code
const handwritten = new Set([
  'OneNativeMenu',
  'OneNativeSheet',
  'OneNativeSheetContent',
  'OneNativeNavigationStack',
  'OneNativeNavigationSplitView',
  'OneNativeTabView',
  'OneNativeContainerSlot',
  'OneNativePopoverContent',
])

// One's containers with composition the core places itself, and their views
const containers: Readonly<Record<string, string>> = {
  OneNativeArrangementView: 'OneNativeArrangementView',
  OneNativeArrangementSlot: 'UIView',
  OneNativeNavigationStack: 'OneNativeNavigationStackView',
  OneNativeNavigationSplitView: 'OneNativeNavigationSplitViewView',
  OneNativeNavigationSplitViewColumn: 'OneNativeNavigationSplitViewColumnView',
  OneNativeTabView: 'OneNativeTabViewView',
  OneNativeTab: 'UIView',
  OneNativeToolbar: 'OneNativeToolbarView',
  OneNativeToolbarItem: 'OneNativeToolbarMarkerView',
  OneNativeToolbarItemGroup: 'OneNativeToolbarMarkerView',
  OneNativeToolbarSpacer: 'OneNativeToolbarMarkerView',
  OneNativeToolbarDefaultItem: 'OneNativeToolbarMarkerView',
  OneNativeUIKitHost: 'OneNativeUIKitHostView',
  OneNativeContent: 'UIView',
  OneNativeSystemSwitch: 'OneNativeSwitchView',
  OneNativeSystemRadio: 'OneNativeSystemRadioView',
  OneNativeSystemSlider: 'OneNativeSystemSliderView',
  OneNativeSystemDatePicker: 'OneNativeSystemDatePickerView',
  OneNativeSystemColorPicker: 'OneNativeSystemColorPickerView',
  PeachSystemDialog: 'PeachSystemDialogView',
  OneNativeContainerSlot: 'OneNativeContainerSlotView',
}

const keywords = new Set([
  'auto',
  'bool',
  'break',
  'case',
  'catch',
  'char',
  'class',
  'const',
  'default',
  'delete',
  'do',
  'double',
  'else',
  'enum',
  'explicit',
  'export',
  'extern',
  'false',
  'float',
  'for',
  'friend',
  'goto',
  'if',
  'inline',
  'int',
  'long',
  'mutable',
  'namespace',
  'new',
  'operator',
  'private',
  'protected',
  'public',
  'register',
  'return',
  'short',
  'signed',
  'sizeof',
  'static',
  'struct',
  'switch',
  'template',
  'this',
  'throw',
  'true',
  'try',
  'typedef',
  'typeid',
  'typename',
  'union',
  'unsigned',
  'using',
  'virtual',
  'void',
  'volatile',
  'while',
  'id',
  'self',
  'super',
  'nil',
  'YES',
  'NO',
])
const member = (name: string) => (keywords.has(name) ? name + '_' : name)

// a command argument as codegenNativeCommands sends it in the command's json
function commandArgument(type: string, prop: string, value: string) {
  if (type === 'string') return `PeachSwiftUIString(${value})`
  if (type === 'boolean') return `[${value} boolValue]`
  if (type === 'Int32') return `[${value} integerValue]`
  if (type === 'Double') return `[${value} doubleValue]`
  if (type === 'ColorValue') return `PeachProcessedColor(${value})`
  throw new Error(`no core read for ${prop}: ${type}`)
}

// a prop of the decoded record as One's view setter takes it
function prop(type: string, name: string) {
  const value = `p.${member(name)}`
  if (type === 'string') return `(${value} ?: @"")`
  if (type === 'boolean' || type === 'ColorValue') return value
  if (type === 'Int32') return `PeachSwiftUIInteger(${value})`
  if (type === 'Double') return `PeachSwiftUIDouble(${value})`
  throw new Error(`no core read for ${name}: ${type}`)
}

function argument(
  name: string,
  props: Fields,
  arrays: ReadonlyMap<string, string>,
  expression: string,
) {
  if (expression === 'OneNativeStyleDictionary(next.swiftStyle)') return 'style'
  if (expression === 'boundedHeight') return 'header.boundedHeight'
  if (/^@"[^"]*"$/.test(expression)) return expression
  const array = arrays.get(expression)
  if (array) return `p.${member(array)}`
  const used = /\bnext\.(\w+)/.exec(expression)?.[1]
  if (!used || !props[used]) throw new Error(`${name}: unmapped argument ${expression}`)
  return prop(props[used].type, used)
}

// the fields One's view reads from each record of an array prop, with the Fabric props
// struct's defaults for those a JavaScript record leaves out
type ArrayFields = ReadonlyMap<
  string,
  readonly { name: string; defaultValue: string | number }[]
>

const box = (type: string, value: string) =>
  type === 'string' ? `PeachSwiftUIText(${value})` : `@(${value})`

// the struct a control's record decodes to, read in its layout's order
function propsStruct(name: string, layout: readonly SwiftUIProp[], arrays: ArrayFields) {
  const fields: string[] = []
  const reads: string[] = []
  for (const [prop, type] of layout) {
    const field = member(prop)
    if (type === 'string') {
      fields.push(`  NSString* ${field} = nil;`)
      reads.push(`  out.${field} = PeachSwiftUIText(in);`)
    } else if (type === 'boolean') {
      fields.push(`  BOOL ${field} = NO;`)
      reads.push(`  out.${field} = in.optionalFlag().value_or(false);`)
    } else if (type === 'number') {
      fields.push(`  double ${field} = NAN;`)
      reads.push(`  out.${field} = in.number();`)
    } else if (type === 'color') {
      fields.push(`  UIColor* ${field} = nil;`)
      reads.push(`  out.${field} = PeachRecordColor(in.color());`)
    } else if (type === 'strings') {
      fields.push(`  NSArray<NSString*>* ${field} = @[];`)
      reads.push(`  out.${field} = PeachSwiftUITexts(in);`)
    } else {
      fields.push(`  NSArray<NSDictionary*>* ${field} = @[];`)
      const kept = arrays.get(prop)
      const defaults = kept
        ? `@{${kept.map(({ name, defaultValue }) => `@"${name}": @${JSON.stringify(defaultValue)}`).join(', ')}}`
        : 'nil'
      reads.push(`  out.${field} = PeachSwiftUIRecords(in, ${defaults});`)
    }
  }
  return [
    `struct ${name}Props {`,
    ...fields,
    '};',
    `static inline ${name}Props read${name}(peach_container::Reader& in) {`,
    `  ${name}Props out;`,
    ...reads,
    '  return out;',
    '}',
  ]
}

const boxes: Record<string, (name: string) => string> = {
  'NSString *': (name) => `${name} ?: @""`,
  BOOL: (name) => `@(${name})`,
  NSInteger: (name) => `@(${name})`,
  double: (name) => `@(${name})`,
  CGFloat: (name) => `@(${name})`,
}

function events(name: string, props: Fields, bindings: ReturnType<typeof eventBindings>) {
  const lines: string[] = []
  for (const { property, parameters, fields, event, sync } of bindings) {
    const signature = parameters
      .map(({ type, name }) => type + (type.endsWith('*') ? '' : ' ') + name)
      .join(', ')
    const payload = fields
      .map((entry) =>
        'literal' in entry
          ? `@"${entry.field}": @${JSON.stringify(entry.literal)}`
          : `@"${entry.field}": ${boxes[entry.parameter.type](entry.parameter.name)}`,
      )
      .join(', ')
    const notify = sync
      ? ' if (syncStateId) OneNativeSyncDidSetExternally(syncStateId);'
      : ''
    if (sync) {
      if (props.syncStateId?.type !== 'Int32')
        throw new Error(`${name}: sync without syncStateId`)
      lines.push(
        '  const int32_t syncStateId = int32_t(PeachSwiftUIInteger(p.syncStateId));',
      )
    }
    lines.push(
      `  view.${property} = ^(${signature}) {${notify} if (emit) emit(@"${event}", @{${payload}}); };`,
    )
  }
  return lines
}

// each command runs the call One's component view makes for it, its arguments arriving
// in the order the schema declares them, as codegenNativeCommands sends them
function commands(name: string, declared: Record<string, Fields>, source: string) {
  return Object.entries(declared).map(([command, fields]) => {
    const method = new RegExp(`- \\(void\\)${command}:[^{]*\\{(.*?)\\}`).exec(source)?.[1]
    const [statement] = method ? statements(method) : []
    if (!statement) throw new Error(`${name}: no call for command ${command}`)
    const names = Object.keys(fields)
    const call = parts(statement)
      .map(({ label, expression }) => {
        const index = names.indexOf(expression)
        if (index < 0)
          throw new Error(`${name}.${command}: unmapped argument ${expression}`)
        return `${label}:${commandArgument(fields[expression].type, expression, `args[${index}]`)}`
      })
      .join(' ')
    return `  if ([command isEqual:@"${command}"]) return (void)[view ${call}];`
  })
}

function control(
  name: string,
  props: Fields,
  declared: Record<string, Fields>,
  source: string,
) {
  const { viewClass, guard, update } = configuration(name, source)
  // the local array each setter takes, by its variable in updateProps
  const variables = arrayBindings(name, update)
  const arrays: ArrayFields = new Map(
    [...variables.values()].map(({ prop: array, fields }) => [array, fields]),
  )
  const lines: string[] = [
    `  ${viewClass}* view = (${viewClass}*)target;`,
    `  const auto p = peach_swiftui::read${name}(props);`,
  ]
  if (arrays.size)
    lines.push(
      `  std::optional<peach_swiftui::${name}Props> before;`,
      `  if (previous) { auto in = *previous; before = peach_swiftui::read${name}(in); }`,
    )
  for (const statement of statements(update)) {
    const selector = parts(statement)
    const setter = /^set([A-Z]\w*)$/.exec(selector[0].label)
    const array = setter && setter[1][0].toLowerCase() + setter[1].slice(1)
    if (selector[0].label === 'configureAccessibility') {
      lines.push(
        '  [view configureAccessibility:PeachRecordString(header.label) ?: @"" hint:PeachRecordString(header.hint) ?: @""',
        '    value:PeachRecordString(header.value) ?: @"" identifier:PeachRecordString(header.identifier) ?: @""];',
      )
      continue
    }
    const changing = array ? variables.get(array)?.prop : undefined
    const local = new Map(array && changing ? [[array, changing]] : [])
    const call = `[view ${selector
      .map(
        ({ label, expression }) => `${label}:${argument(name, props, local, expression)}`,
      )
      .join(' ')}];`
    lines.push(
      changing
        ? `  if (!before || ![p.${member(changing)} isEqual:before->${member(changing)}]) ${call}`
        : `  ${call}`,
    )
  }
  const bindings = eventBindings(name, source.replace(/\s+/g, ' '))
  lines.push(...events(name, props, bindings))
  const body = [
    `static void configure${name}(UIView* target, const peach_container::SwiftUIHeader& header, peach_container::Reader props, const peach_container::Reader* previous, NSDictionary* style, PeachSwiftUIEmit emit) {`,
    ...lines,
    '}',
    ...(Object.keys(declared).length
      ? [
          `static void command${name}(UIView* target, NSString* command, NSArray* args) {`,
          `  ${viewClass}* view = (${viewClass}*)target;`,
          ...commands(name, declared, source.replace(/\s+/g, ' ')),
          `  [NSException raise:NSInvalidArgumentException format:@"${name} has no command %@", command];`,
          '}',
        ]
      : []),
  ]
  return {
    name,
    arrays,
    commands: Object.keys(declared),
    measuresHeight: bindings.some(({ event }) => event === 'height'),
    viewClass,
    guard,
    body: guard ? [`#if ${guard}`, ...body, '#endif'] : body,
  }
}

function respectsProposedHeight(one: string, name: string) {
  const shadowNode = join(one, 'cpp', `${name}ShadowNode.h`)
  if (!existsSync(shadowNode)) return false
  return /OneNativeMeasuredShadowNode<[^<>]+,\s*true\s*>/.test(
    readFileSync(shadowNode, 'utf8'),
  )
}

// a layout as comma-separated spec strings decoded by PeachSwiftUILayout at startup
function layoutSpec(commands: readonly string[], props: readonly SwiftUIProp[]) {
  for (const command of commands) {
    if (command.includes(',') || command.includes(':'))
      throw new Error(`invalid SwiftUI command name: ${command}`)
  }
  for (const [name, type] of props) {
    if (
      name.includes(',') ||
      name.includes(':') ||
      type.includes(',') ||
      type.includes(':')
    )
      throw new Error(`invalid SwiftUI prop entry: ${name}:${type}`)
  }
  return {
    commands: JSON.stringify(commands.join(',')),
    props: JSON.stringify(props.map(([name, type]) => `${name}:${type}`).join(',')),
  }
}

// One's swiftStyle converted as OneNativeStyleDictionary.h converts it, which the
// record's style fields must follow
function styleReader(one: string) {
  const header = readFileSync(
    join(one, 'ios/Generated/OneNativeStyleDictionary.h'),
    'utf8',
  )
  const declared = [...header.matchAll(/^ {2}if \(([^)]*)\).*?style\[@"(\w+)"\]/gm)].map(
    ([, test, name]) => {
      const type = test.includes('.empty(')
        ? 'string'
        : test.includes('>= 0')
          ? 'number'
          : header.includes(`style[@"${name}"] = @YES`)
            ? 'boolean'
            : 'color'
      return `${name}:${type}`
    },
  )
  const listed = swiftStyleFields.map(([name, type]) => `${name}:${type}`)
  if (declared.join() !== listed.join())
    throw new Error(
      `swiftStyleFields (packages/one-runtime/src/ios/swift-ui-record.ts) no longer match One's OneNativeStyleDictionary.h: ${declared.join()}`,
    )
  const reads = swiftStyleFields.map(([name, type]) => {
    if (type === 'number')
      return `  if (const auto value = in.optionalNumber()) style[@"${name}"] = @(*value);`
    if (type === 'string')
      return `  if (NSString* value = PeachSwiftUIText(in)) style[@"${name}"] = value;`
    if (type === 'boolean')
      return `  if (const auto value = in.optionalFlag()) style[@"${name}"] = @(*value);`
    return `  if (UIColor* value = PeachRecordColor(in.color())) style[@"${name}"] = value;`
  })
  return [
    "// a control's swiftStyle without its css colors, and the css color source of each field",
    'struct PeachSwiftUIStyle {',
    '  NSDictionary* style = nil;',
    '  NSDictionary<NSString*, NSString*>* cssColors = nil;',
    '};',
    'static inline PeachSwiftUIStyle PeachSwiftUIReadStyle(peach_container::Reader& in) {',
    '  if (!in.flag()) return {};',
    '  NSMutableDictionary* style = [NSMutableDictionary new];',
    ...reads,
    '  NSMutableDictionary* css = nil;',
    '  for (uint32_t at = 0, n = in.count(); at < n && in.ok(); ++at) {',
    '    NSString* field = PeachSwiftUIText(in) ?: @"";',
    '    NSString* source = PeachSwiftUIText(in) ?: @"";',
    '    if (!css) css = [NSMutableDictionary new];',
    '    css[field] = source;',
    '  }',
    '  return {style, css};',
    '}',
  ]
}

export function swiftUIControls(
  one: string,
  options?: {
    basenameImports?: boolean
    linkedGroups?: readonly string[]
    partitionGroups?: boolean
    nativeHeaders?: readonly string[]
  },
) {
  const groupDefines =
    options?.linkedGroups &&
    new Set(options.linkedGroups.map((group) => `ONE_GROUP_${group.toUpperCase()}`))
  const activeDefines = new Set<string>()
  const layouts = swiftUISchemaLayouts(
    JSON.parse(readFileSync(join(one, 'schema.json'), 'utf8')),
  )
  const controls = componentViews(one)
    .filter(({ name }) => !handwritten.has(name))
    .map(({ name, props, commands, source }) => {
      if (containers[name]) throw new Error(`${name} is both generated and a container`)
      const glue = control(name, props, commands, source)
      if (glue.guard && (!groupDefines || groupDefines.has(glue.guard))) {
        activeDefines.add(glue.guard)
      }
      const header = join(one, 'ios', glue.viewClass + '.h')
      return {
        ...glue,
        respectsProposedHeight: respectsProposedHeight(one, name),
        layout: layouts[name],
        header: existsSync(header) ? header : undefined,
      }
    })
  const hosted = Object.keys(containers).map((name) => {
    const layout = layouts[name]
    if (!layout) throw new Error(`${name}: no props layout`)
    return { name, layout }
  })
  const activeControls = controls.filter(
    ({ guard }) => !guard || !groupDefines || groupDefines.has(guard),
  )
  const headers = new Set([
    ...(options?.nativeHeaders ?? []),
    ...activeControls.flatMap(({ header }) => (header ? [header] : [])),
  ])
  const nativeSources = new Set<string>()
  for (const header of headers) {
    const implementation = [
      header.replace(/\.h$/, '.mm'),
      header.replace(/\.h$/, '.m'),
    ].find((source) => existsSync(source))
    if (implementation) nativeSources.add(implementation)
    for (const file of implementation ? [header, implementation] : [header])
      for (const [, include] of readFileSync(file, 'utf8').matchAll(
        /^#(?:include|import) "([^"]+)"/gm,
      )) {
        const dependency = join(dirname(file), include)
        if (existsSync(dependency)) headers.add(dependency)
      }
  }
  const entry = ({
    name,
    viewClass,
    guard,
    header,
    commands,
    measuresHeight,
    respectsProposedHeight,
    layout,
  }: (typeof controls)[number]) => {
    const spec = layoutSpec(commands, layout.props)
    const line = `  PeachSwiftUIAddControl(values, @"${name}", ${viewClass}.class, configure${name}, ${header ? 'YES' : 'NO'}, ${commands.length ? `command${name}` : 'NULL'}, ${spec.commands}, ${spec.props}, ${layout.fill ? 'YES' : 'NO'}, ${measuresHeight ? 'YES' : 'NO'}, ${respectsProposedHeight ? 'YES' : 'NO'});`
    return guard ? [`#if ${guard}`, line, '#endif'] : [line]
  }
  const includes = (items: typeof controls) =>
    items.flatMap(({ header, guard }) => {
      if (!header) return []
      const include =
        '#import ' + JSON.stringify(options?.basenameImports ? basename(header) : header)
      return guard ? [`#if ${guard}`, include, '#endif'] : [include]
    })
  const base = options?.partitionGroups
    ? controls.filter(({ guard }) => !guard)
    : controls
  const partitions = new Map<string, typeof controls>()
  if (options?.partitionGroups) {
    for (const control of controls) {
      if (!control.guard) continue
      const group = partitions.get(control.guard)
      if (group) group.push(control)
      else partitions.set(control.guard, [control])
    }
  }
  const linkGroups = [...partitions].map(([condition, controls]) => {
    const symbol = 'PeachSwiftUIControls_' + condition
    return {
      condition,
      symbol,
      source: [
        '#define PEACH_SWIFTUI_GROUP_PART 1',
        `#define ${condition} 1`,
        '#include "PeachSwiftUIControls.h"',
        ...includes(controls),
        ...controls.flatMap(({ body }) => [...body, '']),
        `extern "C" NSDictionary<NSString*, NSArray*>* ${symbol}() {`,
        '  NSMutableDictionary* values = [NSMutableDictionary new];',
        ...controls.flatMap(entry),
        '  return values;',
        '}',
        '',
      ].join('\n'),
    }
  })
  const header = [
    "// generated by peach-globals/build/one-swift-ui-controls.ts from One's schema and component views",
    '// its includer includes PeachContainer.h and swift_ui_record.h first',
    '#pragma once',
    '#include "One-Swift.h"',
    '#include "OneNativeSyncBridge.h"',
    '#include <cmath>',
    '#include <cstring>',
    '#include <optional>',
    ...includes(base),
    '',
    'typedef void (^PeachSwiftUIEmit)(NSString* event, NSDictionary* payload);',
    'typedef void (*PeachSwiftUIConfigure)(UIView*, const peach_container::SwiftUIHeader&, peach_container::Reader,',
    '  const peach_container::Reader*, NSDictionary*, PeachSwiftUIEmit);',
    'typedef void (*PeachSwiftUICommand)(UIView*, NSString*, NSArray*);',
    '',
    'static inline NSString* PeachSwiftUIString(id value) { return [value isKindOfClass:NSString.class] ? value : @""; }',
    'static inline NSString* PeachSwiftUIText(peach_container::Reader& in) {',
    '  const auto value = in.string();',
    '  return value ? [[NSString alloc] initWithBytes:value->data() length:value->size() encoding:NSUTF8StringEncoding] : nil;',
    '}',
    'static inline NSArray<NSString*>* PeachSwiftUITexts(peach_container::Reader& in) {',
    '  NSMutableArray* items = [NSMutableArray new];',
    '  for (uint32_t at = 0, n = in.count(); at < n && in.ok(); ++at) [items addObject:PeachSwiftUIText(in) ?: @""];',
    '  return items;',
    '}',
    '// each record of an array prop as the Fabric props struct converts it: only the fields',
    "// One's view reads, defaulted when a JavaScript record leaves them out",
    'static inline NSArray<NSDictionary*>* PeachSwiftUIRecords(peach_container::Reader& in, NSDictionary* defaults) {',
    '  NSMutableArray* items = [NSMutableArray new];',
    '  for (uint32_t at = 0, n = in.count(); at < n && in.ok(); ++at) {',
    '    NSMutableDictionary* item = [defaults mutableCopy] ?: [NSMutableDictionary new];',
    '    for (uint32_t field = 0, count = in.count(); field < count && in.ok(); ++field) {',
    '      NSString* key = PeachSwiftUIText(in) ?: @"";',
    '      id value = nil;',
    '      switch (int(in.number())) {',
    '        case 0: value = PeachSwiftUIText(in); break;',
    '        case 1: value = @(in.number()); break;',
    '        case 2: value = @(in.flag()); break;',
    '        case 3: {',
    '          NSMutableArray* flags = [NSMutableArray new];',
    '          for (uint32_t flag = 0, total = in.count(); flag < total && in.ok(); ++flag) [flags addObject:@(in.flag())];',
    '          value = flags;',
    '          break;',
    '        }',
    '        default: return @[];',
    '      }',
    '      if (value && (!defaults || defaults[key])) item[key] = value;',
    '    }',
    '    [items addObject:item];',
    '  }',
    '  return items;',
    '}',
    '// an absent number is NaN in the record and 0 in the Fabric props struct',
    'static inline double PeachSwiftUIDouble(double value) { return std::isnan(value) ? 0 : value; }',
    'static inline NSInteger PeachSwiftUIInteger(double value) { return std::isfinite(value) ? NSInteger(value) : 0; }',
    '__attribute__((noinline, unused)) static NSDictionary* PeachSwiftUILayout(const char* commands, const char* props, BOOL fill) {',
    '  NSMutableArray* commandList = [NSMutableArray new];',
    '  for (const char* p = commands; *p;) {',
    "    const char* next = strchr(p, ',');",
    '    size_t len = next ? size_t(next - p) : strlen(p);',
    '    [commandList addObject:[[NSString alloc] initWithBytes:p length:len encoding:NSUTF8StringEncoding]];',
    '    if (!next) break;',
    '    p = next + 1;',
    '  }',
    '  NSMutableArray* propList = [NSMutableArray new];',
    '  for (const char* p = props; *p;) {',
    "    const char* colon = strchr(p, ':');",
    "    const char* next = strchr(colon + 1, ',');",
    '    size_t nameLen = size_t(colon - p);',
    '    size_t typeLen = next ? size_t(next - (colon + 1)) : strlen(colon + 1);',
    '    NSString* name = [[NSString alloc] initWithBytes:p length:nameLen encoding:NSUTF8StringEncoding];',
    '    NSString* type = [[NSString alloc] initWithBytes:colon + 1 length:typeLen encoding:NSUTF8StringEncoding];',
    '    [propList addObject:@[name, type]];',
    '    if (!next) break;',
    '    p = next + 1;',
    '  }',
    '  return @{@"fill": @(fill), @"commands": commandList, @"props": propList};',
    '}',
    '__attribute__((noinline, unused)) static void PeachSwiftUIAddControl(',
    '  NSMutableDictionary* values, NSString* name, Class viewClass, PeachSwiftUIConfigure configure,',
    '  BOOL nativeLayout, PeachSwiftUICommand command, const char* commands, const char* props, BOOL fill, BOOL measuresHeight, BOOL respectsProposedHeight) {',
    '  values[name] = @[viewClass, [NSValue valueWithPointer:(void*)configure], @(nativeLayout),',
    '    [NSValue valueWithPointer:(void*)command], PeachSwiftUILayout(commands, props, fill), @(measuresHeight), @(respectsProposedHeight)];',
    '}',
    '__attribute__((noinline, unused)) static void PeachSwiftUIAddContainer(',
    '  NSMutableDictionary* values, NSString* name, Class viewClass, const char* props, BOOL fill) {',
    '  values[name] = @[viewClass, PeachSwiftUILayout("", props, fill)];',
    '}',
    '',
    ...styleReader(one),
    '',
    'namespace peach_swiftui {',
    ...controls.flatMap(({ name, layout, arrays }) =>
      propsStruct(name, layout.props, arrays),
    ),
    ...hosted.flatMap(({ name, layout }) => propsStruct(name, layout.props, new Map())),
    '}  // namespace peach_swiftui',
    '',
    ...(linkGroups.length ? ['#if !defined(PEACH_SWIFTUI_GROUP_PART)'] : []),
    ...base.flatMap(({ body }) => [...body, '']),
    ...linkGroups.map(
      ({ symbol }) => `extern "C" NSDictionary<NSString*, NSArray*>* ${symbol}();`,
    ),
    ...(linkGroups.length
      ? [
          'extern "C" NSDictionary<NSString*, NSArray*>* PeachSwiftUIEmptyControls() { return @{}; }',
        ]
      : []),
    'static NSDictionary<NSString*, NSArray*>* PeachSwiftUIControls() {',
    '  static NSDictionary* controls = [] {',
    '    NSMutableDictionary* values = [NSMutableDictionary new];',
    ...base.flatMap(entry),
    ...linkGroups.map(
      ({ symbol }) => `    [values addEntriesFromDictionary:${symbol}()];`,
    ),
    '    return values;',
    '  }();',
    '  return controls;',
    '}',
    ...(linkGroups.length ? ['#endif'] : []),
    '',
    "// each container's view and its layout",
    'static NSDictionary<NSString*, NSArray*>* PeachSwiftUIContainers() {',
    '  static NSDictionary* containers = [] {',
    '    NSMutableDictionary* values = [NSMutableDictionary new];',
    ...hosted.map(({ name, layout }) => {
      const spec = layoutSpec([], layout.props)
      return `    PeachSwiftUIAddContainer(values, @"${name}", ${containers[name]}.class, ${spec.props}, ${layout.fill ? 'YES' : 'NO'});`
    }),
    '    return values;',
    '  }();',
    '  return containers;',
    '}',
    '',
  ].join('\n')
  const viewClasses = activeControls
    .filter(({ header }) => !header)
    .map(({ viewClass }) => viewClass)
  return {
    header,
    nativeSources: [...nativeSources],
    headers: [...headers],
    viewClasses,
    defines: [...activeDefines],
    linkGroups,
  }
}
