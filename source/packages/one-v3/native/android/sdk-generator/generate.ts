// generates one/android/<package> from the Android SDK platform: the stub
// sources give every public declaration with its parameter names and
// nullability, and api-versions.xml gives the API level each one arrived in.
// usage: bun native/android/sdk-generator/generate.ts [<sdk>/platforms/android-NN]
import { mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { homedir } from 'node:os'
import { join, resolve } from 'node:path'
import { unzipSync } from 'fflate'

const platform = resolve(
  process.argv[2] ??
    join(
      process.env.ANDROID_HOME ?? join(homedir(), 'Library/Android/sdk'),
      'platforms/android-37.0',
    ),
)
const output = resolve(import.meta.dirname, '../sdk')

type JType =
  | { kind: 'primitive'; name: string }
  | { kind: 'variable'; name: string }
  | { kind: 'class'; name: string; args: JType[] }
  | { kind: 'array'; of: JType }
  | { kind: 'wildcard'; bound?: JType }

interface TypeParam {
  name: string
  bound?: JType
}

interface Param {
  name: string
  type: JType
  nullable: boolean
}

interface Member {
  kind: 'method' | 'constructor' | 'field'
  name: string
  isStatic: boolean
  isAbstract: boolean
  isFinal: boolean
  typeParams: TypeParam[]
  params: Param[]
  varArgs: boolean
  type: JType
  nullable: boolean
  deprecated: boolean
  value?: string
}

interface Declaration {
  pkg: string
  source: string
  binary: string
  ts: string
  kind: 'class' | 'interface' | 'enum' | 'annotation'
  isAbstract: boolean
  isStatic: boolean
  deprecated: boolean
  outer?: Declaration
  typeParams: TypeParam[]
  extends?: JType
  implements: JType[]
  members: Member[]
  constants: string[]
}

const primitives = new Set([
  'int',
  'long',
  'short',
  'byte',
  'float',
  'double',
  'boolean',
  'char',
  'void',
])
const nullableAnnotation = /(?:^|\.)(?:Recently)?Nullable$/

// ---- parsing the stub sources

function stripAnnotations(text: string, found: string[]) {
  let result = ''
  for (let i = 0; i < text.length; i++) {
    if (
      text[i] !== '@' ||
      /[\w$]/.test(text[i - 1] ?? '') ||
      text.startsWith('@interface ', i)
    ) {
      result += text[i]
      continue
    }
    let end = i + 1
    while (end < text.length && /[\w$.]/.test(text[end])) end++
    found.push(text.slice(i + 1, end))
    while (text[end] === ' ') end++
    if (text[end] === '(') {
      let depth = 0
      for (; end < text.length; end++) {
        if (text[end] === '(') depth++
        else if (text[end] === ')' && --depth === 0) break
      }
      end++
    }
    while (text[end] === ' ') end++
    i = end - 1
  }
  return result
}

function splitTop(text: string, separator: string) {
  const parts: string[] = []
  let depth = 0
  let start = 0
  for (let i = 0; i < text.length; i++) {
    const c = text[i]
    if (c === '<' || c === '(') depth++
    else if (c === '>' || c === ')') depth--
    else if (c === separator && depth === 0) {
      parts.push(text.slice(start, i).trim())
      start = i + 1
    }
  }
  const last = text.slice(start).trim()
  if (last) parts.push(last)
  return parts
}

function parseType(text: string): JType {
  let source = text.trim()
  if (source.endsWith('...')) return { kind: 'array', of: parseType(source.slice(0, -3)) }
  if (source.endsWith('[]')) return { kind: 'array', of: parseType(source.slice(0, -2)) }
  if (source === '?') return { kind: 'wildcard' }
  const wildcard = /^\?\s+(extends|super)\s+(.+)$/.exec(source)
  if (wildcard)
    return {
      kind: 'wildcard',
      bound: wildcard[1] === 'extends' ? parseType(wildcard[2]) : undefined,
    }
  const open = source.indexOf('<')
  const name = (open < 0 ? source : source.slice(0, open)).trim()
  if (primitives.has(name)) return { kind: 'primitive', name }
  const args =
    open < 0
      ? []
      : splitTop(source.slice(open + 1, source.lastIndexOf('>')), ',').map(parseType)
  if (!name.includes('.') && !args.length) return { kind: 'variable', name }
  return { kind: 'class', name, args }
}

function parseTypeParams(text: string): TypeParam[] {
  return splitTop(text, ',').map((part) => {
    const match = /^([\w$]+)(?:\s+extends\s+(.+))?$/.exec(part.trim())
    if (!match) throw new Error('type parameter ' + part)
    return {
      name: match[1],
      bound: match[2] ? parseType(splitTop(match[2], '&')[0]) : undefined,
    }
  })
}

// the text inside the <...> that starts at `start`, and the index after it
function angle(text: string, start: number) {
  let depth = 0
  for (let i = start; i < text.length; i++) {
    if (text[i] === '<') depth++
    else if (text[i] === '>' && --depth === 0)
      return { inner: text.slice(start + 1, i), end: i + 1 }
  }
  throw new Error('unbalanced ' + text)
}

const modifierWords = new Set([
  'public',
  'protected',
  'private',
  'static',
  'final',
  'abstract',
  'default',
  'synchronized',
  'native',
  'transient',
  'volatile',
  'strictfp',
  'sealed',
  'non-sealed',
])

function modifiers(text: string) {
  const found = new Set<string>()
  let rest = text.trim()
  for (;;) {
    const match = /^([\w-]+)(?:\s+|$)/.exec(rest)
    if (!match || !modifierWords.has(match[1])) break
    found.add(match[1])
    rest = rest.slice(match[0].length)
  }
  return { found, rest }
}

function parseFile(pkg: string, text: string, declarations: Declaration[]) {
  const stack: Declaration[] = []
  let annotations: string[] = []
  const lines = text
    .replace(/\/\*[\s\S]*?\*\//g, '')
    .split('\n')
    .map((line) => line.trim())
    .filter(Boolean)
  for (const raw of lines) {
    if (raw.startsWith('package ') || raw.startsWith('import ')) continue
    if (raw === '}') {
      stack.pop()
      continue
    }
    const found: string[] = []
    const line = stripAnnotations(raw, found).trim()
    if (!line) {
      annotations.push(...found)
      continue
    }
    // annotations before the declaration describe it; later ones describe parameters
    const leading = /^(?:@[\w$.]+(?:\([^)]*\))?\s*)*/.exec(raw)![0]
    const pending = [...annotations, ...found.slice(0, leading.split('@').length - 1)]
    annotations = []
    const header =
      /^((?:[\w-]+\s+)*)(class|interface|enum|@interface|record)\s+([\w$]+)(.*)\{$/.exec(
        line,
      )
    if (header) {
      const words = modifiers(header[1]).found
      const outer = stack.at(-1)
      let rest = header[4].trim()
      let typeParams: TypeParam[] = []
      if (rest.startsWith('<')) {
        const { inner, end } = angle(rest, 0)
        typeParams = parseTypeParams(inner)
        rest = rest.slice(end).trim()
      }
      const clauses = { extends: '', implements: '' }
      for (const part of rest
        .split(/\b(extends|implements|permits)\b/)
        .reduce<string[][]>((all, piece) => {
          if (/^(extends|implements|permits)$/.test(piece)) all.push([piece])
          else if (all.length) all.at(-1)!.push(piece)
          return all
        }, [])) {
        if (part[0] === 'extends' || part[0] === 'implements')
          clauses[part[0]] = part.slice(1).join('')
      }
      const kind =
        header[2] === 'interface'
          ? 'interface'
          : header[2] === 'enum'
            ? 'enum'
            : header[2] === '@interface'
              ? 'annotation'
              : 'class'
      const supers = splitTop(clauses.extends, ',').map(parseType)
      const declaration: Declaration = {
        pkg,
        source: (outer ? outer.source : pkg) + '.' + header[3],
        binary: (outer ? outer.binary + '$' : pkg + '.') + header[3],
        ts: (outer ? outer.ts + '_' : '') + header[3],
        kind,
        isAbstract: words.has('abstract') || kind === 'interface',
        isStatic: !outer || words.has('static') || kind !== 'class',
        deprecated: pending.some((name) => name.endsWith('Deprecated')),
        outer,
        typeParams,
        extends: kind === 'interface' ? undefined : supers[0],
        implements: [
          ...(kind === 'interface' ? supers : []),
          ...splitTop(clauses.implements, ',').map(parseType),
        ],
        members: [],
        constants: [],
      }
      // javac adds these overloads to every enum, so the source stubs omit them.
      if (kind === 'enum') {
        const type = declaration.source
        declaration.members.push(
          parseMember(declaration, `public static ${type}[] values();`, [])!,
          parseMember(
            declaration,
            `public static ${type} valueOf(java.lang.String name);`,
            [],
          )!,
        )
      }
      if (words.has('public') || words.has('protected') || outer?.kind === 'interface') {
        declarations.push(declaration)
      }
      stack.push(declaration)
      continue
    }
    const owner = stack.at(-1)
    if (!owner) continue
    if (owner.kind === 'enum' && /^[\w$]+\s*[,;]$/.test(line)) {
      owner.constants.push(line.replace(/\s*[,;]$/, ''))
      continue
    }
    const member = parseMember(owner, line, pending)
    if (member) owner.members.push(member)
  }
}

function parseMember(
  owner: Declaration,
  line: string,
  annotations: string[],
): Member | null {
  const body = line
    .replace(/\s*\{ throw new RuntimeException\("Stub!"\); \}$/, '')
    .replace(/;$/, '')
  const hasBody = body !== line.replace(/;$/, '') || line.endsWith('}')
  const { found: words, rest: afterModifiers } = modifiers(body)
  const inInterface = owner.kind === 'interface' || owner.kind === 'annotation'
  if (!words.has('public') && !inInterface) return null
  const deprecated = annotations.some((name) => name.endsWith('Deprecated'))
  const nullable = annotations.some((name) => nullableAnnotation.test(name))
  let rest = afterModifiers.replace(/\s+default\s+.+$/, '')
  const paren = (() => {
    let depth = 0
    for (let i = 0; i < rest.length; i++) {
      if (rest[i] === '<') depth++
      else if (rest[i] === '>') depth--
      else if (rest[i] === '(' && depth === 0) return i
      else if (rest[i] === '=' && depth === 0) return -1
    }
    return -1
  })()
  if (paren < 0) {
    const [declaration, value] = rest.split(/\s*=\s*(.+)$/s)
    const match = /^(.+?)\s+([\w$]+)$/.exec(declaration.trim())
    if (!match) return null
    return {
      kind: 'field',
      name: match[2],
      isStatic: words.has('static') || inInterface,
      isAbstract: false,
      isFinal: words.has('final') || inInterface,
      typeParams: [],
      params: [],
      varArgs: false,
      type: parseType(match[1]),
      nullable,
      deprecated,
      value: value?.trim(),
    }
  }
  let typeParams: TypeParam[] = []
  if (rest.startsWith('<')) {
    const { inner, end } = angle(rest, 0)
    typeParams = parseTypeParams(inner)
    rest = rest.slice(end).trim()
  }
  const open = rest.indexOf('(')
  const head = rest.slice(0, open).trim()
  let depth = 0
  let close = open
  for (; close < rest.length; close++) {
    if (rest[close] === '(') depth++
    else if (rest[close] === ')' && --depth === 0) break
  }
  const params = splitTop(rest.slice(open + 1, close), ',').map((part) => {
    const found: string[] = []
    const clean = stripAnnotations(part, found).trim()
    const match = /^(.+?)\s+([\w$]+)$/.exec(clean)
    if (!match) throw new Error('parameter ' + part + ' in ' + owner.source)
    return {
      name: match[2],
      type: parseType(match[1]),
      nullable: found.some((name) => nullableAnnotation.test(name)),
    }
  })
  const varArgs = /\.\.\.\s+[\w$]+$/.test(
    splitTop(rest.slice(open + 1, close), ',').at(-1) ?? '',
  )
  const nameMatch = /^(?:(.+)\s+)?([\w$]+)$/.exec(head)
  if (!nameMatch) return null
  const isConstructor = !nameMatch[1]
  return {
    kind: isConstructor ? 'constructor' : 'method',
    name: isConstructor ? '<init>' : nameMatch[2],
    isStatic: words.has('static'),
    isAbstract:
      words.has('abstract') ||
      (inInterface && !hasBody && !words.has('static') && !words.has('default')),
    isFinal: words.has('final'),
    typeParams,
    params,
    varArgs,
    type: isConstructor ? { kind: 'primitive', name: 'void' } : parseType(nameMatch[1]),
    nullable,
    deprecated,
  }
}

// ---- api levels

function apiLevels(xml: string) {
  const levels = new Map<string, string>()
  let owner = ''
  for (const match of xml.matchAll(
    /<(class|method|field)\s+name="([^"]+)"(?:\s+since="([^"]+)")?/g,
  )) {
    const name = match[2].replaceAll('&lt;', '<')
    if (match[1] === 'class') owner = name
    const key = match[1] === 'class' ? name : owner + '#' + name
    if (match[3]) levels.set(key, match[3])
  }
  return levels
}

// ---- resolving and emitting

const sdk = unzipSync(
  new Uint8Array(readFileSync(join(platform, 'android-stubs-src.jar'))),
  {
    filter: (file) => file.name.endsWith('.java'),
  },
)
const declarations: Declaration[] = []
for (const [file, bytes] of Object.entries(sdk)) {
  const pkg = file.slice(0, file.lastIndexOf('/')).replaceAll('/', '.')
  parseFile(pkg, new TextDecoder().decode(bytes), declarations)
}
const bySource = new Map(
  declarations.map((declaration) => [declaration.source, declaration]),
)
const levels = apiLevels(readFileSync(join(platform, 'data/api-versions.xml'), 'utf8'))

function typeVariable(
  scope: Declaration | undefined,
  member: Member | undefined,
  name: string,
) {
  const own = member?.typeParams.find((param) => param.name === name)
  if (own) return own
  for (
    let current = scope;
    current;
    current = current.isStatic ? undefined : current.outer
  ) {
    const found = current.typeParams.find((param) => param.name === name)
    if (found) return found
  }
  for (let current = scope?.outer; current; current = current.outer) {
    const found = current.typeParams.find((param) => param.name === name)
    if (found) return found
  }
}

function descriptor(type: JType, scope: Declaration, member?: Member): string {
  switch (type.kind) {
    case 'primitive':
      return {
        int: 'I',
        long: 'J',
        short: 'S',
        byte: 'B',
        float: 'F',
        double: 'D',
        boolean: 'Z',
        char: 'C',
        void: 'V',
      }[type.name]!
    case 'array':
      return '[' + descriptor(type.of, scope, member)
    case 'wildcard':
      return 'Ljava/lang/Object;'
    case 'variable': {
      const bound = typeVariable(scope, member, type.name)?.bound
      return bound ? descriptor(bound, scope, member) : 'Ljava/lang/Object;'
    }
    case 'class': {
      const found = bySource.get(type.name)
      return 'L' + (found ? found.binary : type.name).replaceAll('.', '/') + ';'
    }
  }
}

function since(declaration: Declaration, member?: Member) {
  const owner = declaration.binary.replaceAll('.', '/')
  if (!member) return levels.get(owner)
  if (member.kind === 'field') return levels.get(owner + '#' + member.name)
  const params = [
    ...(member.kind === 'constructor' && !declaration.isStatic && declaration.outer
      ? [{ kind: 'class', name: declaration.outer.source, args: [] } satisfies JType]
      : []),
    ...member.params.map((param) => param.type),
  ]
  return levels.get(
    owner +
      '#' +
      member.name +
      '(' +
      params.map((type) => descriptor(type, declaration, member)).join('') +
      ')' +
      descriptor(member.type, declaration, member),
  )
}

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

const boxed: Record<string, string> = {
  'java.lang.String': 'string',
  'java.lang.Integer': 'number',
  'java.lang.Long': 'number',
  'java.lang.Short': 'number',
  'java.lang.Byte': 'number',
  'java.lang.Float': 'number',
  'java.lang.Double': 'number',
  'java.lang.Boolean': 'boolean',
  'java.lang.Character': 'string',
}

type Substitution = Map<string, JType>

function substitute(type: JType, map: Substitution): JType {
  switch (type.kind) {
    case 'variable':
      return map.get(type.name) ?? type
    case 'array':
      return { kind: 'array', of: substitute(type.of, map) }
    case 'wildcard':
      return type.bound ? { kind: 'wildcard', bound: substitute(type.bound, map) } : type
    case 'class':
      return {
        kind: 'class',
        name: type.name,
        args: type.args.map((arg) => substitute(arg, map)),
      }
    default:
      return type
  }
}

class ModuleWriter {
  imports = new Map<string, Set<string>>()
  constructor(readonly pkg: string) {}

  reference(declaration: Declaration) {
    if (declaration.pkg === this.pkg) return declaration.ts
    const alias = declaration.pkg.replaceAll('.', '_') + '_' + declaration.ts
    let names = this.imports.get(declaration.pkg)
    if (!names) this.imports.set(declaration.pkg, (names = new Set()))
    names.add(declaration.ts + ' as ' + alias)
    return alias
  }

  // `position` decides how strings and interfaces read: a parameter accepts a
  // JavaScript implementation of an interface, a result of CharSequence is a string
  type(type: JType, position: 'parameter' | 'result', variables: Set<string>): string {
    switch (type.kind) {
      case 'primitive':
        return type.name === 'boolean'
          ? 'boolean'
          : type.name === 'char'
            ? 'string'
            : type.name === 'void'
              ? 'void'
              : 'number'
      case 'array': {
        const item = this.type(type.of, position, variables)
        return /[|&()]/.test(item) ? `(${item})[]` : item + '[]'
      }
      case 'wildcard':
        return type.bound ? this.type(type.bound, position, variables) : 'any'
      case 'variable':
        return variables.has(type.name) ? type.name : 'any'
      case 'class': {
        if (boxed[type.name]) return boxed[type.name]
        if (type.name === 'java.lang.Object')
          return position === 'parameter' ? 'unknown' : 'any'
        if (type.name === 'java.lang.CharSequence')
          return position === 'parameter'
            ? 'string | ' + this.reference(bySource.get(type.name)!)
            : 'string'
        const found = bySource.get(type.name)
        if (!found) return 'any'
        const name = this.reference(found)
        const args = found.typeParams.length
          ? '<' +
            found.typeParams
              .map((_, index) =>
                type.args[index]
                  ? this.type(type.args[index], 'result', variables)
                  : 'any',
              )
              .join(', ') +
            '>'
          : ''
        if (position === 'parameter' && found.kind === 'interface') {
          const lambda = this.lambda(found, type.args, variables)
          return `$Implement<${name}${args}>` + (lambda ? ` | (${lambda})` : '')
        }
        return name + args
      }
    }
  }

  lambda(declaration: Declaration, args: JType[], variables: Set<string>) {
    const method = singleAbstract(declaration)
    if (!method) return null
    const map: Substitution = new Map(
      declaration.typeParams.map((param, index) => [
        param.name,
        args[index] ?? { kind: 'wildcard' },
      ]),
    )
    const scope = new Set([...variables])
    return this.signature({ ...method.member, typeParams: [] }, map, scope, '=>')
  }

  signature(member: Member, map: Substitution, variables: Set<string>, arrow = ':') {
    const scope = new Set([
      ...variables,
      ...(member.kind === 'constructor'
        ? []
        : member.typeParams.map((param) => param.name)),
    ])
    const params = member.params.map((param, index) => {
      const last = member.varArgs && index === member.params.length - 1
      let type = this.type(substitute(param.type, map), 'parameter', scope)
      if (param.nullable) type += ' | null'
      const name = reserved.has(param.name) ? param.name + '_' : param.name
      return (last ? '...' : '') + name + ': ' + type
    })
    const result =
      member.kind === 'constructor'
        ? ''
        : this.type(substitute(member.type, map), 'result', scope)
    const nullable =
      member.nullable && result !== 'void' && result !== 'any' ? ' | null' : ''
    const generics =
      member.typeParams.length && member.kind !== 'constructor'
        ? '<' + member.typeParams.map((param) => param.name + ' = any').join(', ') + '>'
        : ''
    return (
      generics +
      '(' +
      params.join(', ') +
      ')' +
      (member.kind === 'constructor' ? '' : ` ${arrow} ` + result + nullable)
    )
  }

  // a supertype names the declaration itself, never its JavaScript conversion
  base(type: JType, variables: Set<string>) {
    const found = type.kind === 'class' ? bySource.get(type.name) : undefined
    if (!found || type.kind !== 'class') return null
    const args = found.typeParams.length
      ? '<' +
        found.typeParams
          .map((_, index) =>
            type.args[index] ? this.type(type.args[index], 'result', variables) : 'any',
          )
          .join(', ') +
        '>'
      : ''
    return this.reference(found) + args
  }

  header() {
    const lines = [
      '// generated by native/android/sdk-generator/generate.ts; do not edit',
    ]
    for (const [pkg, names] of [...this.imports].sort(([a], [b]) => a.localeCompare(b)))
      lines.push(
        `import type { ${[...names].sort().join(', ')} } from 'one/android/${pkg}'`,
      )
    lines.push('type $Implement<T> = T | Partial<T>')
    return lines.join('\n') + '\n'
  }
}

function abstractMethods(
  declaration: Declaration,
  seen = new Set<Declaration>(),
): Member[] {
  if (seen.has(declaration)) return []
  seen.add(declaration)
  const own = declaration.members.filter(
    (member) =>
      member.kind === 'method' &&
      member.isAbstract &&
      !member.isStatic &&
      !['equals', 'hashCode', 'toString'].includes(member.name),
  )
  const inherited = declaration.implements.flatMap((type) => {
    const parent = type.kind === 'class' ? bySource.get(type.name) : undefined
    return parent ? abstractMethods(parent, seen) : []
  })
  const all = [...own]
  for (const member of inherited)
    if (
      !all.some(
        (other) =>
          other.name === member.name && other.params.length === member.params.length,
      )
    )
      all.push(member)
  return all
}

function singleAbstract(declaration: Declaration) {
  const methods = abstractMethods(declaration)
  return methods.length === 1 ? { member: methods[0] } : null
}

const objectType: JType = { kind: 'class', name: 'java.lang.Object', args: [] }

function superclassOf(declaration: Declaration): JType | undefined {
  if (
    declaration.kind === 'interface' ||
    declaration.kind === 'annotation' ||
    declaration.source === 'java.lang.Object'
  )
    return
  if (declaration.extends) return declaration.extends
  return declaration.kind === 'enum'
    ? {
        kind: 'class',
        name: 'java.lang.Enum',
        args: [{ kind: 'class', name: declaration.source, args: [] }],
      }
    : objectType
}

// every instance or static method with this name the declaration reaches, with
// the superclass's type arguments applied, own declarations first
function inheritedMethods(
  declaration: Declaration,
  map: Substitution,
  isStatic: boolean,
  seen = new Set<Declaration>(),
) {
  const result: Array<{ member: Member; map: Substitution; owner: Declaration }> = []
  if (seen.has(declaration)) return result
  seen.add(declaration)
  for (const member of declaration.members)
    if (member.kind === 'method' && member.isStatic === isStatic)
      result.push({ member, map, owner: declaration })
  const superclass = superclassOf(declaration)
  const parents = [
    ...(superclass ? [superclass] : []),
    ...(isStatic ? [] : declaration.implements),
    ...(!isStatic &&
    !superclass &&
    !declaration.implements.length &&
    declaration.source !== 'java.lang.Object'
      ? [objectType]
      : []),
  ]
  for (const type of parents) {
    if (type.kind !== 'class') continue
    const parent = bySource.get(type.name)
    if (!parent) continue
    const next: Substitution = new Map(
      parent.typeParams.map((param, index) => [
        param.name,
        type.args[index]
          ? substitute(type.args[index], map)
          : ({ kind: 'wildcard' } satisfies JType),
      ]),
    )
    result.push(...inheritedMethods(parent, next, isStatic, seen))
  }
  return result
}

function literal(member: Member) {
  const value = member.value
  if (!value || !member.isFinal || !member.isStatic) return null
  if (value === 'true' || value === 'false') return value
  const number = /^(-?)(0x[0-9a-fA-F]+|\d+(?:\.\d+)?(?:[eE][-+]?\d+)?)[lLfFdD]?$/.exec(
    value,
  )
  if (number) {
    const parsed = Number(number[1] + number[2])
    return Number.isSafeInteger(parsed) || !Number.isInteger(parsed)
      ? String(parsed)
      : null
  }
  if (value.startsWith('"')) {
    try {
      return JSON.stringify(JSON.parse(value))
    } catch {
      return null
    }
  }
  return null
}

function doc(declaration: Declaration, member?: Member) {
  const level = since(declaration, member)
  const tags = [
    ...(level && Number.parseFloat(level) > 1 ? ['@since API ' + level] : []),
    ...((member ?? declaration).deprecated ? ['@deprecated'] : []),
  ]
  return tags.length ? `/** ${tags.join(' ')} */ ` : ''
}

function emitDeclaration(writer: ModuleWriter, declaration: Declaration) {
  const variables = new Set(declaration.typeParams.map((param) => param.name))
  const generics = declaration.typeParams.length
    ? '<' + declaration.typeParams.map((param) => param.name + ' = any').join(', ') + '>'
    : ''
  const identity: Substitution = new Map()
  const lines: string[] = []
  const members: string[] = []
  const statics: string[] = []
  // a class lists what its interfaces add, and an interface restates a name two
  // parents declare, so neither relies on TypeScript merging Java's overloads
  const methodNames = (
    isStatic: boolean,
    all: Array<{ member: Member; owner: Declaration }>,
  ) => {
    const names = new Set(
      declaration.members
        .filter((member) => member.kind === 'method' && member.isStatic === isStatic)
        .map((member) => member.name),
    )
    if (isStatic) return names
    const owners = new Map<string, Set<Declaration>>()
    for (const { member, owner } of all) {
      if (owner === declaration) continue
      if (
        declaration.kind !== 'interface' &&
        declaration.kind !== 'annotation' &&
        owner.kind === 'interface'
      )
        names.add(member.name)
      let set = owners.get(member.name)
      if (!set) owners.set(member.name, (set = new Set()))
      set.add(owner)
    }
    for (const [name, set] of owners) if (set.size > 1) names.add(name)
    return names
  }
  for (const isStatic of [false, true]) {
    const all = inheritedMethods(declaration, identity, isStatic)
    for (const name of [...methodNames(isStatic, all)].sort()) {
      const seen = new Set<string>()
      for (const { member, map, owner } of all) {
        if (member.name !== name) continue
        const signature = writer.signature(member, map, variables)
        const key = signature
        if (seen.has(key)) continue
        seen.add(key)
        const line =
          (owner === declaration ? doc(declaration, member) : '') +
          (isStatic ? 'static ' : '') +
          name +
          signature
        ;(isStatic && declaration.kind === 'interface' ? statics : members).push(
          isStatic && declaration.kind === 'interface' ? name + signature : line,
        )
      }
    }
  }
  for (const member of declaration.members) {
    if (member.kind !== 'field') continue
    const value = literal(member)
    const type =
      value ??
      writer.type(member.type, 'result', member.isStatic ? new Set() : variables) +
        (member.nullable ? ' | null' : '')
    const line =
      doc(declaration, member) +
      (member.isFinal ? 'readonly ' : '') +
      member.name +
      ': ' +
      type
    if (member.isStatic)
      (declaration.kind === 'interface' ? statics : members).push(
        declaration.kind === 'interface' ? line : 'static ' + line,
      )
    else members.push(line)
  }
  if (declaration.kind === 'enum')
    for (const constant of declaration.constants)
      members.push(`static readonly ${constant}: ${declaration.ts}`)
  if (declaration.kind === 'interface' || declaration.kind === 'annotation') {
    const parents = declaration.implements
      .map((type) => writer.base(type, variables))
      .filter((type) => type !== null)
    const base = parents.length
      ? parents
      : [writer.base({ kind: 'class', name: 'java.lang.Object', args: [] }, variables)!]
    lines.push(
      `${doc(declaration)}export interface ${declaration.ts}${generics}${base.length ? ' extends ' + base.join(', ') : ''} {`,
    )
    lines.push(
      ...members.filter((line) => !line.includes('static ')).map((line) => '  ' + line),
    )
    lines.push('}')
    lines.push(`export declare const ${declaration.ts}: {`)
    lines.push(`  [Symbol.hasInstance](value: unknown): value is ${declaration.ts}`)
    lines.push(...statics.map((line) => '  ' + line))
    lines.push('}')
    return lines.join('\n')
  }
  const constructors = declaration.members.filter(
    (member) => member.kind === 'constructor',
  )
  const superclass = superclassOf(declaration)
  const parent = superclass ? writer.base(superclass, variables) : null
  lines.push(
    `${doc(declaration)}export declare ${declaration.isAbstract ? 'abstract ' : ''}class ${declaration.ts}${generics}${parent ? ' extends ' + parent : ''} {`,
  )
  if (!constructors.length || declaration.kind === 'enum')
    lines.push('  protected constructor()')
  for (const member of declaration.kind === 'enum' ? [] : constructors) {
    const outer =
      !declaration.isStatic && declaration.outer
        ? [
            {
              name: 'outer',
              type: {
                kind: 'class',
                name: declaration.outer.source,
                args: [],
              } satisfies JType,
              nullable: false,
            },
          ]
        : []
    lines.push(
      '  ' +
        doc(declaration, member) +
        'constructor' +
        writer.signature(
          { ...member, params: [...outer, ...member.params] },
          identity,
          variables,
        ),
    )
  }
  lines.push(...members.map((line) => '  ' + line))
  lines.push('}')
  return lines.join('\n')
}

rmSync(join(output, 'types'), { recursive: true, force: true })
rmSync(join(output, 'modules'), { recursive: true, force: true })
mkdirSync(join(output, 'types'), { recursive: true })
mkdirSync(join(output, 'modules'), { recursive: true })
const packages = Map.groupBy(declarations, (declaration) => declaration.pkg)
let classes = 0
let methods = 0
for (const [pkg, group] of [...packages].sort(([a], [b]) => a.localeCompare(b))) {
  group.sort((a, b) => a.ts.localeCompare(b.ts))
  const writer = new ModuleWriter(pkg)
  const body = group.map((declaration) => emitDeclaration(writer, declaration)).join('\n')
  writeFileSync(join(output, 'types', pkg + '.d.ts'), writer.header() + body + '\n')
  writeFileSync(
    join(output, 'modules', pkg + '.mjs'),
    "import { javaClass } from 'one/android-runtime'\n" +
      group
        .map(
          (declaration) =>
            `export const ${declaration.ts} = /* @__PURE__ */ javaClass(${JSON.stringify(declaration.binary)})`,
        )
        .join('\n') +
      '\n',
  )
  classes += group.length
  methods += group.reduce(
    (total, declaration) =>
      total + declaration.members.filter((member) => member.kind !== 'field').length,
    0,
  )
}
console.log(
  `${packages.size} packages, ${classes} classes, ${methods} methods and constructors`,
)
