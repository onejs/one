// generates one/linux/<Namespace> from GObject Introspection XML, the source
// gjs and PyGObject are generated from. usage:
// bun native/linux/gir-generator/generate.ts <gir directory>...
import { mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { XMLParser } from 'fast-xml-parser'

// the libraries the Linux host links, with what they include
const roots = [
  'Gtk-4.0',
  'Adw-1',
  'WebKit-6.0',
  'Soup-3.0',
  'GstApp-1.0',
  'GstVideo-1.0',
  'GstAudio-1.0',
  'GstPbutils-1.0',
  'GioUnix-2.0',
  'GLibUnix-2.0',
]
const directories = process.argv.slice(2).map((path) => resolve(path))
if (!directories.length) throw new Error('usage: generate.ts <gir directory>...')
const output = resolve(import.meta.dirname, '../gir')

type Node = Record<string, any>
// a parsed element's children of one kind; listed kinds always parse as arrays
const children = (node: Node, kind: string): Node[] => node[kind] ?? []
const listed = new Set([
  'include',
  'namespace',
  'class',
  'interface',
  'record',
  'union',
  'enumeration',
  'bitfield',
  'function',
  'callback',
  'constant',
  'alias',
  'ctor',
  'method',
  'property',
  'glib:signal',
  'field',
  'implements',
  'prerequisite',
  'parameter',
  'member',
  'type',
  'virtual-method',
])
const parser = new XMLParser({
  ignoreAttributes: false,
  attributeNamePrefix: '',
  isArray: (name) => listed.has(name),
  // the parser refuses a key named constructor
  transformTagName: (name) => (name === 'constructor' ? 'ctor' : name),
  // documentation is large and unused here
  updateTag: (name) =>
    name === 'doc' || name === 'doc-deprecated' || name === 'source-position'
      ? false
      : name,
})

function girPath(name: string) {
  for (const directory of directories) {
    const file = join(directory, name + '.gir')
    if (readdirSync(directory).includes(name + '.gir')) return file
  }
  throw new Error('missing ' + name + '.gir')
}

interface Namespace {
  name: string
  version: string
  node: Node
  includes: string[]
}

const namespaces = new Map<string, Namespace>()
function load(id: string) {
  const name = id.slice(0, id.lastIndexOf('-'))
  if (namespaces.has(name)) return
  const document = parser.parse(readFileSync(girPath(id), 'utf8'))
  const node: Node = document.repository.namespace[0]
  const includes: Node[] = document.repository.include ?? []
  namespaces.set(name, {
    name,
    version: node.version,
    node,
    includes: includes.map((include) => include.name),
  })
  for (const include of includes) load(include.name + '-' + include.version)
}
for (const root of roots) load(root)

// ---- declarations

interface Declaration {
  ns: string
  name: string
  kind:
    | 'class'
    | 'interface'
    | 'record'
    | 'union'
    | 'enumeration'
    | 'bitfield'
    | 'callback'
    | 'alias'
  node: Node
}
const declarations = new Map<string, Declaration>()
for (const ns of namespaces.values()) {
  for (const kind of [
    'class',
    'interface',
    'record',
    'union',
    'enumeration',
    'bitfield',
    'callback',
    'alias',
  ] as const)
    for (const node of children(ns.node, kind)) {
      if (node.introspectable === '0' && kind !== 'record') continue
      declarations.set(ns.name + '.' + node.name, {
        ns: ns.name,
        name: node.name,
        kind,
        node,
      })
    }
}

// enumeration values are part of the C ABI, so modules carry them as literals
function enumMembers(node: Node) {
  const members: Node[] = node.member ?? []
  const seen = new Set<string>()
  return members
    .map((member): [string, number] => [
      String(member.name).toUpperCase(),
      Number(member.value),
    ])
    .filter(([key]) => /^[A-Z_]/.test(key) && !seen.has(key) && seen.add(key))
}

function lookup(name: string, ns: string) {
  return declarations.get(name.includes('.') ? name : ns + '.' + name)
}

// gio's closure versions of property accessors omit the GError argument.
const dbusHandlers = new Map([
  ['method_call_closure', 'DBusInterfaceMethodCallFunc'],
  [
    'get_property_closure',
    '((connection: DBusConnection, sender: string | null, path: string, iface: string, name: string) => GLib_Variant | null)',
  ],
  [
    'set_property_closure',
    '((connection: DBusConnection, sender: string | null, path: string, iface: string, name: string, value: GLib_Variant) => boolean)',
  ],
  ['bus_acquired_closure', 'BusAcquiredCallback'],
  ['name_acquired_closure', 'BusNameAcquiredCallback'],
  ['name_lost_closure', 'BusNameLostCallback'],
  ['name_appeared_closure', 'BusNameAppearedCallback'],
  ['name_vanished_closure', 'BusNameVanishedCallback'],
])

const numbers = new Set([
  'gint',
  'guint',
  'gint8',
  'guint8',
  'gint16',
  'guint16',
  'gint32',
  'guint32',
  'gint64',
  'guint64',
  'glong',
  'gulong',
  'gshort',
  'gushort',
  'gsize',
  'gssize',
  'gdouble',
  'gfloat',
  'gchar',
  'guchar',
  'goffset',
  'gintptr',
  'guintptr',
  'GType',
  'gunichar',
  'long double',
  'int',
  'double',
  'time_t',
  'off_t',
  'pid_t',
  'uid_t',
  'dev_t',
  'socklen_t',
  'GLib.Pid',
  'GLib.Quark',
  'GLib.Type',
])
const reserved = new Set([
  'arguments',
  'await',
  'break',
  'case',
  'catch',
  'class',
  'const',
  'continue',
  'debugger',
  'default',
  'delete',
  'do',
  'else',
  'enum',
  'eval',
  'export',
  'extends',
  'false',
  'finally',
  'for',
  'function',
  'if',
  'implements',
  'import',
  'in',
  'instanceof',
  'interface',
  'let',
  'new',
  'null',
  'package',
  'private',
  'protected',
  'public',
  'return',
  'static',
  'super',
  'switch',
  'this',
  'throw',
  'true',
  'try',
  'typeof',
  'var',
  'void',
  'while',
  'with',
  'yield',
])

class ModuleWriter {
  imports = new Map<string, Set<string>>()
  constructor(readonly ns: string) {}

  reference(declaration: Declaration) {
    if (declaration.ns === this.ns) return declaration.name
    const alias = declaration.ns + '_' + declaration.name
    let names = this.imports.get(declaration.ns)
    if (!names) this.imports.set(declaration.ns, (names = new Set()))
    names.add(declaration.name + ' as ' + alias)
    return alias
  }

  // the TypeScript type of a <type> or <array> child of node
  // names in a <type> are relative to `ns`, the namespace that declared it
  type(node: Node, position: 'parameter' | 'result', ns = this.ns): string {
    if (node.array) {
      const array: Node = node.array
      // the host passes guint8 arrays as bytes
      if (
        array.name === 'GLib.ByteArray' ||
        array.name === 'GLib.Bytes' ||
        array.type?.[0]?.name === 'guint8'
      )
        return 'Uint8Array'
      const item = this.type(array, position, ns)
      return /[|&()]/.test(item) ? `(${item})[]` : item + '[]'
    }
    const type: Node | undefined = node.type?.[0]
    if (!type) return 'any'
    const name: string = type.name ?? ''
    if (name === 'none') return 'void'
    if (name === 'gboolean') return 'boolean'
    if (name === 'utf8' || name === 'filename') return 'string'
    if (numbers.has(name)) return 'number'
    if (
      name === 'gpointer' ||
      name === 'gconstpointer' ||
      name === 'GObject.Value' ||
      name === 'va_list'
    )
      return 'any'
    if (
      name === 'GLib.List' ||
      name === 'GLib.SList' ||
      name === 'GLib.PtrArray' ||
      name === 'GLib.Array'
    ) {
      const item = this.type(type, position, ns)
      return /[|&()]/.test(item) ? `(${item})[]` : item + '[]'
    }
    if (name === 'GLib.HashTable') return 'Record<string, any>'
    const found = lookup(name, ns)
    if (!found) return 'any'
    if (found.kind === 'alias') return this.type(found.node, position, found.ns)
    if (found.kind === 'enumeration' || found.kind === 'bitfield')
      return this.reference(found)
    return this.reference(found)
  }

  // parameters JavaScript passes and the values it gets back, following gjs: out
  // arguments and a result come back together, array lengths and user data drop out
  signature(
    callable: Node,
    owner: Declaration | null,
    constructor = false,
    ns = owner?.ns ?? this.ns,
  ) {
    const params: Node[] = callable.parameters?.parameter ?? []
    const hidden = new Set<number>()
    for (const param of params) {
      for (const key of ['closure', 'destroy'])
        if (param[key] !== undefined) hidden.add(Number(param[key]))
      const length = param.array?.length
      if (length !== undefined) hidden.add(Number(length))
    }
    const returned = callable['return-value']
    const resultLength = returned?.array?.length
    if (resultLength !== undefined) hidden.add(Number(resultLength))
    const inputs: string[] = []
    const outputs: string[] = []
    params.forEach((param, index) => {
      if (hidden.has(index) || param.varargs !== undefined) return
      const direction = param.direction ?? 'in'
      const type = this.type(param, direction === 'in' ? 'parameter' : 'result', ns)
      if (direction !== 'out') {
        const name = reserved.has(param.name) ? param.name + '_' : param.name
        const handler =
          ns === 'Gio' && type === 'GObject_Closure' && dbusHandlers.get(name)
        const optional =
          param.nullable === '1' ||
          param['allow-none'] === '1' ||
          (ns === 'Gio' &&
            name === 'connection' &&
            (callable.name === 'BusNameLostCallback' ||
              callable.name === 'BusNameVanishedCallback'))
        inputs.push(
          `${name}: ${type}${handler ? ' | ' + handler : ''}${optional ? ' | null' : ''}`,
        )
      }
      if (direction !== 'in') outputs.push(type)
    })
    let result =
      constructor && owner
        ? this.reference(owner)
        : returned && returned.skip !== '1'
          ? this.type(returned, 'result', ns)
          : 'void'
    if (result !== 'void' && returned?.nullable === '1' && !constructor)
      result += ' | null'
    const values = [...(result === 'void' ? [] : [result]), ...outputs]
    const resultType =
      values.length === 0
        ? 'void'
        : values.length === 1
          ? values[0]
          : '[' + values.join(', ') + ']'
    return {
      inputs,
      resultType,
      key: inputs.map((input) => input.slice(input.indexOf(':'))).join(','),
    }
  }

  header() {
    const lines = ['// generated by native/linux/gir-generator/generate.ts; do not edit']
    for (const [ns, names] of [...this.imports].sort(([a], [b]) => a.localeCompare(b)))
      lines.push(`import type { ${[...names].sort().join(', ')} } from 'one/linux/${ns}'`)
    return lines.join('\n') + '\n'
  }
}

const usable = (node: Node) =>
  node.introspectable !== '0' &&
  node['shadowed-by'] === undefined &&
  !!(node.shadows ?? node.name)
// a member name TypeScript reads only when quoted
const quoted = (name: string) =>
  /^[A-Za-z_$][\w$]*$/.test(name) ? name : JSON.stringify(name)
const memberName = (node: Node) => node.shadows ?? node.name

function parentsOf(declaration: Declaration): Declaration[] {
  const parents: Declaration[] = []
  if (declaration.kind === 'class' && declaration.node.parent) {
    const parent = lookup(declaration.node.parent, declaration.ns)
    if (parent) parents.push(parent)
  }
  const links: Node[] =
    declaration.node[declaration.kind === 'interface' ? 'prerequisite' : 'implements'] ??
    []
  for (const link of links) {
    const parent = lookup(link.name, declaration.ns)
    if (parent) parents.push(parent)
  }
  return parents
}

// every method with a name the declaration reaches, its own first
function reachable(
  declaration: Declaration,
  seen = new Set<Declaration>(),
): Array<{ node: Node; owner: Declaration }> {
  if (seen.has(declaration)) return []
  seen.add(declaration)
  const own = children(declaration.node, 'method')
    .filter(usable)
    .map((node) => ({ node, owner: declaration }))
  return [...own, ...parentsOf(declaration).flatMap((parent) => reachable(parent, seen))]
}

function emit(writer: ModuleWriter, declaration: Declaration) {
  const { node, name, kind } = declaration
  if (kind === 'alias') return `export type ${name} = ${writer.type(node, 'result')}`
  if (kind === 'callback') {
    const { inputs, resultType } = writer.signature(node, null)
    return `export type ${name} = (${inputs.join(', ')}) => ${resultType}`
  }
  if (kind === 'enumeration' || kind === 'bitfield') {
    const lines = enumMembers(node).map(([key, value]) => `  ${key} = ${value},`)
    return `export declare enum ${name} {\n${lines.join('\n')}\n}`
  }
  const lines: string[] = []
  const body: string[] = []
  const statics: string[] = []
  for (const constructor of children(node, 'ctor').filter(usable)) {
    const { inputs, resultType } = writer.signature(constructor, declaration, true)
    statics.push(
      `static ${quoted(memberName(constructor))}(${inputs.join(', ')}): ${resultType}`,
    )
  }
  for (const fn of children(node, 'function').filter(usable)) {
    const { inputs, resultType } = writer.signature(fn, declaration)
    statics.push(`static ${quoted(memberName(fn))}(${inputs.join(', ')}): ${resultType}`)
  }
  // a static a superclass also declares keeps the superclass's signatures, so the
  // class's static side still extends its parent's
  const staticNames = new Set(statics.map((line) => line.slice(7, line.indexOf('('))))
  for (
    let parent =
      kind === 'class' && node.parent ? lookup(node.parent, declaration.ns) : undefined;
    parent;
  ) {
    for (const [list, isConstructor] of [
      [children(parent.node, 'ctor'), true],
      [children(parent.node, 'function'), false],
    ] as const)
      for (const entry of list.filter(usable)) {
        const name = quoted(memberName(entry))
        if (!staticNames.has(name)) continue
        const { inputs, resultType } = writer.signature(entry, parent, isConstructor)
        const line = `static ${name}(${inputs.join(', ')}): ${resultType}`
        if (!statics.includes(line)) statics.push(line)
      }
    parent = parent.node.parent ? lookup(parent.node.parent, parent.ns) : undefined
  }
  // a class lists what its interfaces add and restates names its parents share,
  // so TypeScript never merges overloads across the hierarchy
  const all = reachable(declaration)
  const names = new Set(
    all.filter(({ owner }) => owner === declaration).map(({ node }) => memberName(node)),
  )
  const owners = new Map<string, Set<Declaration>>()
  for (const { node: method, owner } of all) {
    if (owner === declaration) continue
    if (kind === 'class' && owner.kind === 'interface') names.add(memberName(method))
    let set = owners.get(memberName(method))
    if (!set) owners.set(memberName(method), (set = new Set()))
    set.add(owner)
  }
  for (const [method, set] of owners) if (set.size > 1) names.add(method)
  const methodNames = new Set(all.map(({ node }) => memberName(node)))
  // signal overloads share connect with any method of that name
  if (methodNames.has('connect')) names.add('connect')
  for (const method of [...names].sort()) {
    const seen = new Set<string>()
    for (const { node: entry, owner } of all) {
      if (memberName(entry) !== method) continue
      const { inputs, resultType, key } = writer.signature(
        entry,
        declaration,
        false,
        owner.ns,
      )
      const signature = key + '=>' + resultType
      if (seen.has(signature)) continue
      seen.add(signature)
      body.push(`${quoted(method)}(${inputs.join(', ')}): ${resultType}`)
    }
  }
  if (kind === 'class' || kind === 'interface') {
    for (const property of children(node, 'property').filter(usable)) {
      const key = String(property.name).replaceAll('-', '_')
      if (methodNames.has(key) || !/^[a-z_]\w*$/i.test(key)) continue
      const readonly = property.writable !== '1' || property['construct-only'] === '1'
      body.push(
        `${readonly ? 'readonly ' : ''}${key}: ${writer.type(property, 'result')}`,
      )
    }
    const signals: Node[] = (node['glib:signal'] ?? []).filter(usable)
    if (signals.length || kind === 'class') {
      for (const signal of signals) {
        const { inputs, resultType } = writer.signature(signal, declaration)
        body.push(
          `connect(signal: '${signal.name}', callback: (self: ${name}${inputs.length ? ', ' + inputs.join(', ') : ''}) => ${resultType}): number`,
        )
      }
      body.push('connect(signal: string, callback: (...args: any[]) => any): number')
      if (declaration.ns === 'GObject' && name === 'Object')
        body.push('disconnect(id: number): void')
    }
  } else {
    for (const field of children(node, 'field')) {
      if (
        field.private === '1' ||
        field.readable === '0' ||
        !field.type ||
        methodNames.has(field.name)
      )
        continue
      body.push(
        `${field.writable === '1' ? '' : 'readonly '}${field.name}: ${writer.type(field, 'result')}`,
      )
    }
  }
  if (kind === 'interface') {
    const parents = parentsOf(declaration).map((parent) => writer.reference(parent))
    lines.push(
      `export interface ${name}${parents.length ? ' extends ' + parents.join(', ') : ''} {`,
    )
    lines.push(...body.map((line) => '  ' + line))
    lines.push('}')
    lines.push(`export declare const ${name}: {`)
    lines.push(`  [Symbol.hasInstance](value: unknown): value is ${name}`)
    lines.push(...statics.map((line) => '  ' + line.replace(/^static /, '')))
    lines.push('}')
    return lines.join('\n')
  }
  const parent =
    kind === 'class' && node.parent ? lookup(node.parent, declaration.ns) : undefined
  lines.push(
    `export declare ${node.abstract === '1' ? 'abstract ' : ''}class ${name}${parent ? ' extends ' + writer.reference(parent) : ''} {`,
  )
  lines.push('  protected constructor()')
  lines.push(...statics.map((line) => '  ' + line), ...body.map((line) => '  ' + line))
  lines.push('}')
  return lines.join('\n')
}

rmSync(output, { recursive: true, force: true })
mkdirSync(join(output, 'types'), { recursive: true })
mkdirSync(join(output, 'modules'), { recursive: true })
let count = 0
for (const ns of [...namespaces.values()].sort((a, b) => a.name.localeCompare(b.name))) {
  const writer = new ModuleWriter(ns.name)
  const own = [...declarations.values()]
    .filter((declaration) => declaration.ns === ns.name)
    .sort((a, b) => a.name.localeCompare(b.name))
  const parts = own.map((declaration) => emit(writer, declaration))
  const functions = children(ns.node, 'function').filter(usable)
  for (const fn of functions) {
    const { inputs, resultType } = writer.signature(fn, null)
    const name = memberName(fn)
    // a reserved word is still a valid export name
    if (reserved.has(name))
      parts.push(
        `declare function ${name}_(${inputs.join(', ')}): ${resultType}\nexport { ${name}_ as ${name} }`,
      )
    else
      parts.push(`export declare function ${name}(${inputs.join(', ')}): ${resultType}`)
  }
  const constants = children(ns.node, 'constant').filter(
    (constant) => constant.introspectable !== '0' && /^[A-Za-z_]\w*$/.test(constant.name),
  )
  for (const constant of constants) {
    const type = writer.type(constant, 'result')
    const value =
      type === 'number' && Number.isFinite(Number(constant.value))
        ? String(Number(constant.value))
        : type === 'string'
          ? JSON.stringify(String(constant.value))
          : type
    parts.push(`export declare const ${constant.name}: ${value}`)
  }
  writeFileSync(
    join(output, 'types', ns.name + '.d.ts'),
    writer.header() + parts.join('\n') + '\n',
  )
  // classes and functions resolve on first use, so a name the installed library lacks fails only when called
  const load = (loader: string, name: string) =>
    `/* @__PURE__ */ ${loader}(${JSON.stringify(ns.name)}, ${JSON.stringify(ns.version)}, ${JSON.stringify(name)})`
  const values = new Map<string, string>([
    ...own
      .filter(
        ({ kind, node }) =>
          kind !== 'callback' && kind !== 'alias' && node.introspectable !== '0',
      )
      .map(({ name, kind, node }): [string, string] => [
        name,
        kind === 'enumeration' || kind === 'bitfield'
          ? JSON.stringify(Object.fromEntries(enumMembers(node)))
          : load('giType', name),
      ]),
    ...functions.map((fn): [string, string] => [
      memberName(fn),
      load('giFunction', memberName(fn)),
    ]),
    ...constants.map((constant): [string, string] => {
      const type = writer.type(constant, 'result')
      const value = String(constant.value)
      return [
        constant.name,
        type === 'boolean'
          ? String(value === 'true')
          : type !== 'string' && Number.isFinite(Number(value))
            ? String(Number(value))
            : JSON.stringify(value),
      ]
    }),
  ])
  writeFileSync(
    join(output, 'modules', ns.name + '.mjs'),
    "import { giFunction, giType } from 'one/linux-runtime'\n" +
      [...values]
        .map(([value, resolved]) => {
          return reserved.has(value)
            ? `const ${value}_ = ${resolved}\nexport { ${value}_ as ${value} }`
            : `export const ${value} = ${resolved}`
        })
        .join('\n') +
      '\n',
  )
  count += own.length
}
console.log(`${namespaces.size} namespaces, ${count} declarations`)
