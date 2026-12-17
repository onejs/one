import { existsSync, readFileSync, readdirSync } from 'node:fs'
import { dirname, join } from 'node:path'

// one generates Fabric views from its SwiftUI schema. both hosts read their selectors
// and event bindings so the Swift and Objective-C++ outputs use the same inputs.

export type Fields = Record<string, { type: string; default?: string | number | boolean }>
type Schema = {
  components: {
    name: string
    props: Fields
    commands?: Record<string, Fields>
  }[]
  payloads: Record<string, { fields: Fields }>
  enums: Record<string, Record<string, number>>
}

function readSchema(one: string): Schema {
  return JSON.parse(readFileSync(join(one, 'schema.json'), 'utf8'))
}

const payloadTypes: Record<string, [string, unknown]> = {
  boolean: ['Bool', false],
  'boolean[]': ['[Bool]', []],
  Double: ['Double', 0],
  string: ['String', ''],
}

// the prop One's `<Name>Payload(next.prop)` header converts
const payloadProp = (expression: string) =>
  /^\w+Payload\(next\.(\w+)\)$/.exec(expression)?.[1]

// the Swift rows that header builds from a schema payload array
function payloadRows(schema: Schema, props: Fields, prop: string) {
  const item = /^ReadonlyArray<(\w+)>$/.exec(props[prop]?.type ?? '')?.[1]
  const fields = item && schema.payloads[item]?.fields
  if (!fields) return undefined
  const entries = Object.entries(fields).map(([field, { type, default: value }]) => {
    const mapped =
      payloadTypes[type] ?? (schema.enums[type] ? payloadTypes.string : undefined)
    if (!mapped) throw new Error(`unmapped payload field ${item}.${field}: ${type}`)
    const [swiftType, implicit] = mapped
    return `"${field}": row["${field}"] as? ${swiftType} ?? ${JSON.stringify(value ?? implicit)}`
  })
  return `(spec["${prop}"] as? [Spec] ?? []).map { row -> [String: Any] in [${entries.join(', ')}] }`
}

// the guest container conformance for a view whose component view mounts its
// children through the native view
function childMounting(viewClass: string, source: string) {
  const body = (selector: string) =>
    new RegExp(`- \\(void\\)${selector}ComponentView:[\\s\\S]*?\\n\\}`)
      .exec(source)?.[0]
      .replace(/\s+/g, ' ')
  const mount = body('mountChild')
  if (!mount) return undefined
  if (/\[_nativeView insertChild:\[self composableFor:child\] at:index\]/.test(mount))
    return `extension ${viewClass}: OneGuestIncrementalContainer {}`
  const split =
    /if \(index == 0\) \[_nativeView (\w+):child\]; else \[_nativeView (\w+):child\];/
  const mounts = split.exec(mount)
  const unmounts = split.exec(body('unmountChild') ?? '')
  if (!mounts || !unmounts) return undefined
  return [
    `extension ${viewClass}: OneGuestIncrementalContainer {`,
    `  func insertChild(_ child: UIView, at index: Int) { if index == 0 { ${mounts[1]}(child) } else { ${mounts[2]}(child) } }`,
    // each unmount ignores a child it does not hold, as the indexed Objective-C++ unmount does
    `  func removeChild(_ child: UIView) { ${unmounts[1]}(child); ${unmounts[2]}(child) }`,
    '}',
  ].join('\n')
}

export function statements(body: string) {
  const found: string[] = []
  let at = 0
  while ((at = body.indexOf('[_nativeView ', at)) !== -1) {
    let depth = 0
    let end = at
    for (; end < body.length; ++end) {
      if (body[end] === '[') ++depth
      else if (body[end] === ']' && --depth === 0) break
    }
    found.push(body.slice(at + '[_nativeView '.length, end))
    at = end
  }
  return found
}

// splits "configure:a label:b" into its selector parts at bracket depth zero
export function parts(statement: string) {
  const result: { label: string; expression: string }[] = []
  let depth = 0
  let start = 0
  const flush = (end: number) => {
    const text = statement.slice(start, end).trim()
    const colon = text.indexOf(':')
    if (colon < 0) throw new Error('unparsed selector part: ' + text)
    result.push({ label: text.slice(0, colon), expression: text.slice(colon + 1).trim() })
  }
  for (let index = 0; index < statement.length; ++index) {
    const char = statement[index]
    if (char === '[' || char === '(') ++depth
    else if (char === ']' || char === ')') --depth
    else if (
      depth === 0 &&
      /\s/.test(char) &&
      /^\s*[A-Za-z]\w*:/.test(statement.slice(index)) &&
      index > start &&
      statement.slice(start, index).includes(':')
    ) {
      flush(index)
      start = index
    }
  }
  flush(statement.length)
  return result
}

type EventParameter = { type: string; name: string }
// an event field carries a block parameter or a string the component view writes itself
export type EventField =
  | { field: string; parameter: EventParameter }
  | { field: string; literal: string }

export function eventBindings(name: string, source: string) {
  const bindings: {
    property: string
    parameters: EventParameter[]
    event: string
    fields: EventField[]
    sync: boolean
  }[] = []
  for (const match of source.matchAll(
    /_nativeView\.(\w+) = \^(?:\(([^)]*)\))? ?\{(.*?)\};/g,
  )) {
    const [, property, parameterList = '', body] = match
    const parameters = parameterList
      .split(',')
      .map((parameter) => parameter.trim())
      .filter(Boolean)
      .map((parameter) => {
        const typed = /^(NSString \*|BOOL|NSInteger|double|CGFloat)\s*(\w+)$/.exec(
          parameter.replace(/NSString \* ?/, 'NSString *'),
        )
        if (!typed) throw new Error(`${name}: unparsed event parameter ${parameter}`)
        return { type: typed[1], name: typed[2] }
      })
    if (/update(?:MeasuredHeight)?:height\]/.test(body)) {
      bindings.push({
        property,
        parameters,
        event: 'height',
        fields: [{ field: 'height', parameter: parameters[0] }],
        sync: false,
      })
      continue
    }
    const call = /emitter->(\w+)\(\s*\{([^}]*)\}\s*\)/.exec(body)
    if (!call) throw new Error(`${name}: unmapped event block ${property}`)
    const fields = [...call[2].matchAll(/\.(\w+) = ([^,]+)/g)].map(
      ([, field, expression]): EventField => {
        const literal = /^std::string\("([^"\\]*)"\)$/.exec(expression.trim())?.[1]
        if (literal !== undefined) return { field, literal }
        const parameter = parameters.find(({ name }) =>
          new RegExp(`\\b${name}\\b`).test(expression),
        )
        if (!parameter)
          throw new Error(`${name}: event field ${field} reads no parameter`)
        return { field, parameter }
      },
    )
    bindings.push({
      property,
      parameters,
      fields,
      event: call[1],
      sync: body.includes('OneNativeSyncDidSetExternally'),
    })
  }
  if (source.includes('OneNativeForwardSwiftStyleEvents')) {
    const parameters = ['name', 'value'].map((name) => ({ type: 'NSString *', name }))
    bindings.push({
      property: 'onSwiftStyleEvent',
      parameters,
      fields: parameters.map((parameter) => ({ field: parameter.name, parameter })),
      event: 'onNativeSDKEvent',
      sync: false,
    })
  }
  return bindings
}

export function configuration(name: string, source: string) {
  const viewClass = /_nativeView = \[(\w+) new\]/.exec(source)?.[1]
  if (!viewClass) throw new Error(`${name}: no native view class`)
  const guard = /^#if (ONE_GROUP_\w+)$/m.exec(source)?.[1]
  // One's hand-written views wrap long calls, so parsing reads whitespace as single spaces
  const update = /- \(void\)updateProps:[\s\S]*?\n\}/
    .exec(source)?.[0]
    ?.replace(/\s+/g, ' ')
  if (!update) throw new Error(`${name}: no updateProps`)
  return { viewClass, guard, update }
}

export function arrayBindings(name: string, body: string) {
  const bindings = new Map<
    string,
    { prop: string; fields: { name: string; defaultValue: string | number }[] }
  >()
  for (const [, item, prop, variable, element] of body.matchAll(
    /for \(const auto &(\w+) : next\.(\w+)\) \[(\w+) addObject:(.*?)\];/g,
  )) {
    if (element === `RCTNSStringFromString(${item})`) {
      bindings.set(variable, { prop, fields: [] })
      continue
    }
    const fields = [
      ...element.matchAll(
        new RegExp(`@"(\\w+)" ?: (RCTNSStringFromString|@)\\(${item}\\.\\w+\\)`, 'g'),
      ),
    ].map(([, name, kind]) => ({ name, defaultValue: kind === '@' ? 0 : '' }))
    if (!fields.length) throw new Error(`${name}: unmapped array ${prop}`)
    bindings.set(variable, { prop, fields })
  }
  return bindings
}

export function componentViews(one: string, selected?: readonly string[]) {
  const schema = readSchema(one)
  // generated views first, then the views One writes by hand in the same shape
  const folders = [join(one, 'ios/Generated'), join(one, 'ios')]
  const files = folders.map((folder) => new Set(readdirSync(folder)))
  return schema.components.flatMap(({ name, props, commands = {} }) => {
    if (selected && !selected.includes(name)) return []
    const file = `${name}ComponentView.mm`
    const folder = folders.find((_, index) => files[index].has(file))
    if (!folder) return []
    // the component's one One view, which a hand-written view may keep under its own name
    const raw = readFileSync(join(folder, file), 'utf8')
    const view = /\b(_\w+) = \[OneNative\w+View new\]/.exec(raw)?.[1]
    if (!view) return []
    const source = raw.replace(new RegExp(`\\b${view}\\b`, 'g'), '_nativeView')
    return [{ name, props, commands, source, file: join(folder, file) }]
  })
}

export function swiftGuestControls(
  one: string,
  names: readonly string[],
  linkedGroups?: readonly string[],
) {
  const watched = [join(one, 'schema.json')]
  const defines = new Set<string>()
  const schema = readSchema(one)
  const views = componentViews(one, names)
  const conformances: string[] = []
  const groupDefines =
    linkedGroups &&
    new Set(linkedGroups.map((group) => `ONE_GROUP_${group.toUpperCase()}`))
  const entries = views.flatMap(({ name, props, source, file }) => {
    const { viewClass, guard, update } = configuration(name, source)
    if (guard) {
      if (groupDefines && !groupDefines.has(guard)) return []
      defines.add(guard)
    }
    const arrays = arrayBindings(name, update)
    const conformance = childMounting(viewClass, source)
    if (conformance) conformances.push(conformance)
    const folder = dirname(file)
    const namedSwift = join(folder, viewClass + '.swift')
    const classDeclaration = new RegExp(
      `^[\\t ]*(?:(?:public|open|final)[\\t ]+)*class[\\t ]+${viewClass}\\b`,
      'm',
    )
    const swift = existsSync(namedSwift)
      ? namedSwift
      : readdirSync(folder)
          .filter((name) => name.endsWith('.swift'))
          .map((name) => join(folder, name))
          .find((path) => classDeclaration.test(readFileSync(path, 'utf8')))
    if (!swift) throw new Error(`${name}: no Swift source for ${viewClass}`)
    const declaration = readFileSync(swift, 'utf8')
    watched.push(file, swift)
    const initializer = /public (?:override )?init\(\)/.test(declaration)
      ? '()'
      : '(frame: .zero)'
    const lines = [
      `  "${name}": { existing, spec, previous, style, emit in`,
      `    let view = existing as? ${viewClass} ?? ${viewClass}${initializer}`,
    ]
    for (const statement of statements(update)) {
      const selector = parts(statement)
      const first = selector[0].label
      if (first === 'configureAccessibility') {
        lines.push(
          '    let access = spec["accessibility"] as? Spec ?? [:]',
          '    view.configureAccessibility(access["label"] as? String ?? "", hint: access["hint"] as? String ?? "", value: access["value"] as? String ?? "", identifier: access["identifier"] as? String ?? spec["testID"] as? String ?? "")',
        )
        continue
      }
      const withLabel = /^(\w+)With([A-Z])(\w*)$/.exec(first)
      const args = selector.map(({ label, expression }, index) => {
        const array = arrays.get(expression)
        const payload = payloadProp(expression)
        let value: string
        if (payload) {
          const rows = payloadRows(schema, props, payload)
          if (!rows) throw new Error(`${name}: unmapped guest argument ${expression}`)
          value = rows
        } else if (expression === 'OneNativeStyleDictionary(next.swiftStyle)')
          value = 'style'
        else if (expression === 'boundedHeight')
          value = 'spec["boundedHeight"] as? Bool ?? false'
        else if (/^@"[^"]*"$/.test(expression)) value = expression.slice(1)
        else if (array?.fields.length) {
          const entries = array.fields
            .map(
              ({ name, defaultValue }) =>
                `"${name}": row["${name}"] as? ${typeof defaultValue === 'number' ? 'Double' : 'String'} ?? ${JSON.stringify(defaultValue)}`,
            )
            .join(', ')
          value = `(spec["${array.prop}"] as? [Spec] ?? []).map { row in [${entries}] }`
        } else if (array) value = `spec["${array.prop}"] as? [String] ?? []`
        else {
          const prop = /\bnext\.(\w+)/.exec(expression)?.[1] ?? ''
          const types: Record<string, [string, string | boolean | number]> = {
            string: ['String', ''],
            boolean: ['Bool', false],
            Double: ['Double', 0],
            Int32: ['Int', 0],
          }
          const field = props[prop]
          const type = field?.type
          if (type === 'ColorValue') value = `spec["${prop}"].flatMap(oneControlColor)`
          else if (type && types[type]) {
            const [swiftType, implicitDefault] = types[type]
            value = `spec["${prop}"] as? ${swiftType} ?? ${JSON.stringify(field.default ?? implicitDefault)}`
            if (type === 'Int32') value = `.init(clamping: ${value})`
          } else throw new Error(`${name}: unmapped guest argument ${expression}`)
        }
        const argLabel = index
          ? label
          : withLabel
            ? withLabel[2].toLowerCase() + withLabel[3]
            : ''
        return argLabel ? argLabel + ': ' + value : value
      })
      const call = `view.${withLabel?.[1] ?? first}(${args.join(', ')})`
      const array =
        arrays.get(selector[0].expression)?.prop ?? payloadProp(selector[0].expression)
      lines.push(
        array
          ? `    if previous == nil || (spec["${array}"] as? NSArray) != (previous?["${array}"] as? NSArray) { ${call} }`
          : `    ${call}`,
      )
    }
    for (const { property, parameters, fields, event, sync } of eventBindings(
      name,
      source.replace(/\s+/g, ' '),
    )) {
      const payload =
        fields
          .map((entry) =>
            'literal' in entry
              ? `"${entry.field}": ${JSON.stringify(entry.literal)}`
              : `"${entry.field}": ${entry.parameter.name}`,
          )
          .join(', ') || ':'
      const signature = parameters.map(({ name }) => name).join(', ')
      lines.push(
        `    view.${property} = { ${signature ? signature + ' in ' : ''}emit("${event}", [${payload}], ${sync}) }`,
      )
    }
    lines.push('    return view', '  },')
    return lines.join('\n')
  })
  for (const name of names) {
    if (!views.some((view) => view.name === name))
      throw new Error(`no generated device component for ${name}`)
  }
  return {
    source: [
      'import UIKit',
      ...conformances,
      'let guestControls: [String: (UIView?, Spec, Spec?, Spec, @escaping (String, Spec, Bool) -> Void) -> UIView] = [',
      ...entries,
      ']',
      '',
    ].join('\n'),
    defines: [...defines].sort(),
    watched,
  }
}
