import { definitionSyntax, generate, string, tokenize, tokenTypes, url } from 'css-tree'
import { utf8 } from '../../web/client'
import { decodeIdentifier } from './css-identifiers'
import { compileCSSPropertySyntax } from './css-property-compiler'
import { compileCSSQueryPayload } from './css-query-compiler'
import { compileDOMSelectorList, compileStyleRules } from './dom-stylesheet'
export { parseMediaQueryWithCssTree } from './dom-media-parse'
import {
  CUSTOM_PROPERTY,
  DeclarationFlag,
  GeneratedPseudo,
  PCSS_MAGIC,
  PCSS_VERSION,
  Section,
  SelectorOp,
  TokenKind,
  type DOMDeclaration,
} from './pcssContract'

type IR = ReturnType<typeof compileStyleRules>
type Selector = IR['rules'][number]['selector']
type Part = Selector['parts'][number]
type Layer = IR['root']

export type KeyframeRecord = { offset: number; declarations: readonly DOMDeclaration[] }

type CompileOptions = {
  keyframes?: readonly KeyframeRecord[]
  selectors?: readonly Selector[]
  propertyId?: (name: string) => number | undefined
  observeBlock?: (index: number, declarations: readonly DOMDeclaration[]) => void
}

class Bytes {
  private buffer = new Uint8Array(256)
  private view = new DataView(this.buffer.buffer)
  size = 0

  private reserve(count: number) {
    const offset = this.size
    this.size += count
    if (this.size > this.buffer.length) {
      const next = new Uint8Array(Math.max(this.size, this.buffer.length * 2))
      next.set(this.buffer)
      this.buffer = next
      this.view = new DataView(next.buffer)
    }
    return offset
  }

  words(...words: number[]) {
    const offset = this.reserve(words.length * 4)
    words.forEach((word, i) => this.view.setUint32(offset + 4 * i, word, true))
  }

  double(value: number) {
    const offset = this.reserve(8)
    this.view.setFloat64(offset, value, true)
  }

  write(value: Uint8Array) {
    const offset = this.reserve(value.length)
    this.buffer.set(value, offset)
  }

  align() {
    const offset = this.reserve(-this.size & 3)
    this.buffer.fill(0, offset, this.size)
  }

  bytes() {
    return this.buffer.subarray(0, this.size)
  }
}

const kinds: Readonly<Record<number, TokenKind>> = {
  [tokenTypes.Ident]: TokenKind.Ident,
  [tokenTypes.Function]: TokenKind.Function,
  [tokenTypes.Hash]: TokenKind.Hash,
  [tokenTypes.String]: TokenKind.String,
  [tokenTypes.Url]: TokenKind.Url,
  [tokenTypes.Delim]: TokenKind.Delim,
  [tokenTypes.CDO]: TokenKind.Delim,
  [tokenTypes.CDC]: TokenKind.Delim,
  [tokenTypes.Number]: TokenKind.Number,
  [tokenTypes.Percentage]: TokenKind.Percentage,
  [tokenTypes.Dimension]: TokenKind.Dimension,
  [tokenTypes.WhiteSpace]: TokenKind.Whitespace,
  [tokenTypes.Comma]: TokenKind.Comma,
  [tokenTypes.Colon]: TokenKind.Colon,
  [tokenTypes.Semicolon]: TokenKind.Semicolon,
  [tokenTypes.LeftSquareBracket]: TokenKind.OpenSquare,
  [tokenTypes.RightSquareBracket]: TokenKind.CloseSquare,
  [tokenTypes.LeftParenthesis]: TokenKind.OpenRound,
  [tokenTypes.RightParenthesis]: TokenKind.CloseRound,
  [tokenTypes.LeftCurlyBracket]: TokenKind.OpenCurly,
  [tokenTypes.RightCurlyBracket]: TokenKind.CloseCurly,
  [tokenTypes.AtKeyword]: TokenKind.AtKeyword,
}

const relativeUnit =
  /^(?:[rc]?em|[rc]?ex|[rc]?ch|r?lh|r?cap|r?ic|[sld]?v(?:w|h|i|b|min|max)|cq(?:w|h|i|b|min|max))$/i
const systemColor =
  /^(?:accentcolor(?:text)?|activetext|button(?:border|face|text)|canvas(?:text)?|field(?:text)?|graytext|highlight(?:text)?|linktext|mark(?:text)?|selecteditem(?:text)?|visitedtext)$/i

function keyFor(part: Part): [number, string | number] | undefined {
  if (part.ids.length) return [SelectorOp.Id, part.ids[0]!]
  if (part.classes.length) return [SelectorOp.Class, part.classes[0]!]
  if (part.tag) return [SelectorOp.Tag, part.tag]
  if (part.attributes?.length) return [SelectorOp.Attribute, part.attributes[0]!.name]
  for (const filter of part.filters ?? []) {
    if (filter.kind !== 'match' || filter.selectors.length !== 1) continue
    const key = keyFor(filter.selectors[0]!.parts.at(-1)!)
    if (key) return key
  }
  if (part.states) return [SelectorOp.State, part.states & -part.states]
}

const combinatorOpcode = {
  '>': SelectorOp.Parent,
  ' ': SelectorOp.Ancestor,
  '+': SelectorOp.Previous,
  '~': SelectorOp.Preceding,
}
const relativeCombinatorOpcode = {
  '>': SelectorOp.Child,
  ' ': SelectorOp.Descendant,
  '+': SelectorOp.Next,
  '~': SelectorOp.Following,
}

// Peach runtime 0.1.2429 and older refuse a sheet with any other stamp, and newer ones ignore it
const sheetStamp = 3517657691

export async function compileNativeStylesheet(
  source: string,
  options: CompileOptions = {},
): Promise<Uint8Array> {
  return compileStylesheetRecords(source, sheetStamp, options)
}

// the selectors asked for last, since an app looks elements up by the same few again and again
const selectorRecords = new Map<string, Uint8Array>()

export function compileDOMSelector(source: string, fingerprint: number) {
  const key = `${fingerprint} ${source}`
  let record = selectorRecords.get(key)
  if (record) selectorRecords.delete(key)
  else {
    let selectors: ReturnType<typeof compileDOMSelectorList>
    try {
      selectors = compileDOMSelectorList(source)
    } catch (error) {
      if (!(error instanceof SyntaxError)) throw error
    }
    if (!selectors) throw new DOMException('Invalid selector: ' + source, 'SyntaxError')
    // the compiler returns a view of a larger buffer
    record = compileStylesheetRecords('', fingerprint, { selectors }).slice()
    const [oldest] = selectorRecords.keys()
    if (oldest !== undefined && selectorRecords.size === 256)
      selectorRecords.delete(oldest)
  }
  selectorRecords.set(key, record)
  return record
}

export function compileStylesheetRecords(
  source: string,
  fingerprint: number,
  options: CompileOptions = {},
): Uint8Array {
  const sections = new Map<Section, Bytes>()
  function section(kind: Section) {
    const existing = sections.get(kind)
    if (existing) return existing
    const buffer = new Bytes()
    sections.set(kind, buffer)
    return buffer
  }

  const atoms = new Map<string, number>()
  function atom(text: string) {
    const existing = atoms.get(text)
    if (existing !== undefined) return existing
    const index = atoms.size + 1
    atoms.set(text, index)
    const bytes = utf8(text)
    const output = section(Section.Atoms)
    output.words(bytes.length)
    output.write(bytes)
    output.align()
    return index
  }

  const tokens = section(Section.Tokens)
  const tokenRanges = new Map<string, { first: number; count: number; flags: number }>()
  function tokenRange(value: string) {
    const existing = tokenRanges.get(value)
    if (existing) return existing
    const first = tokens.size / 20
    let flags = 0
    tokenize(value, (type, start, end) => {
      if (type === tokenTypes.Comment) return
      const kind = kinds[type] ?? TokenKind.Bad
      const text = value.slice(start, end)
      let name = 0
      let number = 0
      let tokenFlags = 0
      const numeric =
        kind === TokenKind.Number ||
        kind === TokenKind.Percentage ||
        kind === TokenKind.Dimension
      if (numeric) {
        const prefix = /^[+-]?(?:[0-9]*\.[0-9]+|[0-9]+)(?:e[+-]?[0-9]+)?/i.exec(text)?.[0]
        if (!prefix) throw new Error('invalid numeric CSS token')
        number = Number(prefix)
        tokenFlags = /^[+-]?[0-9]+$/.test(prefix) ? 1 : 0
        if (kind === TokenKind.Dimension) {
          const unit = decodeIdentifier(text.slice(prefix.length))
          name = atom(unit)
          if (relativeUnit.test(unit)) flags |= DeclarationFlag.Relative
        }
      } else if (kind === TokenKind.Ident || kind === TokenKind.Function) {
        const ident = decodeIdentifier(
          kind === TokenKind.Function ? text.slice(0, -1) : text,
        )
        name = atom(ident)
        if (kind === TokenKind.Function) {
          if (/^(?:var|env|attr|if)$/i.test(ident)) flags |= DeclarationFlag.Substitution
          if (/^light-dark$/i.test(ident)) flags |= DeclarationFlag.Appearance
        } else {
          if (/^currentcolor$/i.test(ident)) flags |= DeclarationFlag.CurrentColor
          if (systemColor.test(ident)) flags |= DeclarationFlag.Appearance
        }
      } else if (kind === TokenKind.String) name = atom(string.decode(text))
      else if (kind === TokenKind.Url) name = atom(url.decode(text))
      else if (kind === TokenKind.Hash || kind === TokenKind.AtKeyword)
        name = atom(decodeIdentifier(text.slice(1)))
      else if (kind === TokenKind.Delim || kind === TokenKind.Bad) name = atom(text)
      tokens.words(kind | (tokenFlags << 8), name)
      tokens.double(number)
      const raw =
        numeric ||
        (kind === TokenKind.Whitespace && text !== ' ') ||
        text.includes(String.fromCharCode(92)) ||
        kind === TokenKind.String ||
        kind === TokenKind.Url
      tokens.words(raw ? atom(text) : 0)
    })
    const result = { first, count: tokens.size / 20 - first, flags }
    tokenRanges.set(value, result)
    return result
  }

  const declarations = section(Section.Declarations)
  const blocks = section(Section.Blocks)
  const blockIds = new Map<readonly DOMDeclaration[], number>()
  function block(entries: readonly DOMDeclaration[], important = false) {
    const existing = blockIds.get(entries)
    if (existing !== undefined) return existing
    const index = blocks.size / 8
    blockIds.set(entries, index)
    blocks.words(declarations.size / 16, entries.length)
    for (const [name, value] of entries) {
      if (typeof value !== 'string')
        throw new Error('stylesheet declaration must be CSS text')
      const { first, count, flags } = tokenRange(value)
      const property = name.startsWith('--')
        ? CUSTOM_PROPERTY
        : (options.propertyId?.(name) ?? 0)
      if (!Number.isInteger(property) || property < 0 || property > CUSTOM_PROPERTY)
        throw new Error('invalid CSS property ID')
      declarations.words(
        property | ((flags | (important ? DeclarationFlag.Important : 0)) << 16),
        atom(name),
        first,
        count,
      )
    }
    options.observeBlock?.(index, entries)
    return index
  }

  const instructions = section(Section.Instructions)
  const selectors = section(Section.Selectors)
  const selectorLists = section(Section.SelectorLists)
  const selectorIds = new Map<Selector, number>()
  function selectorList(list: readonly Selector[]) {
    const ids = list.map(selectorId)
    const first = selectorLists.size / 4
    for (const id of ids) selectorLists.words(id)
    return first
  }

  function selectorId(selector: Selector) {
    const existing = selectorIds.get(selector)
    if (existing !== undefined) return existing
    const code = new Bytes()
    const emit = (op: SelectorOp, a = 0, b = 0, c = 0, d = 0) =>
      code.words(op, a, b, c, d)
    function tests(part: Part) {
      if (part.tag) emit(SelectorOp.Tag, atom(part.tag))
      for (const name of part.ids) emit(SelectorOp.Id, atom(name))
      for (const name of part.classes) emit(SelectorOp.Class, atom(name))
      for (const attr of part.attributes ?? []) {
        const mode = attr.caseFlag === 'i' ? 1 : attr.caseFlag === 's' ? 2 : 0
        emit(SelectorOp.Attribute, atom(attr.name), atom(attr.value), attr.operator, mode)
      }
      if (part.scope) emit(SelectorOp.Scope)
      if (part.states) emit(SelectorOp.State, part.states)
      if (part.root) emit(SelectorOp.Root)
      if (part.empty) emit(SelectorOp.Empty)
      if (part.edges) emit(SelectorOp.Edges, part.edges)
      for (const ranges of part.langs ?? []) emit(SelectorOp.Lang, atom(ranges))
      for (const nth of part.nth ?? []) {
        const flags = (nth.of.length << 2) | (nth.last ? 1 : 0) | (nth.type ? 2 : 0)
        emit(SelectorOp.Nth, nth.a, nth.b, selectorList(nth.of), flags)
      }
      const onlyTest =
        !code.size &&
        selector.parts.length === 1 &&
        !part.combinator &&
        part.filters?.length === 1
      for (const { kind, selectors: candidates } of part.filters ?? []) {
        if (onlyTest && kind === 'match' && candidates.length === 1) {
          const parts = candidates[0]!.parts
          const [compound] = parts
          // inline the match while keeping the outer selector's specificity.
          if (
            parts.length === 1 &&
            compound &&
            !compound.generated &&
            !compound.combinator
          ) {
            tests(compound)
            continue
          }
        }
        const op = kind === 'has' ? SelectorOp.Has : SelectorOp.Logical
        emit(op, selectorList(candidates), candidates.length, Number(kind === 'not'))
      }
    }
    for (let step = 0; step < selector.parts.length; step++) {
      const i = selector.relative ? step : selector.parts.length - 1 - step
      const part = selector.parts[i]!
      if (part.generated && part.generated >= GeneratedPseudo.SliderThumb) {
        // a core without a slider's parts refuses a sheet that names one, so to it this is a ::before of a tag that no
        // element has
        emit(SelectorOp.PseudoElement, GeneratedPseudo.Before, part.generated)
        emit(SelectorOp.Tag, atom('-webkit-slider'))
      } else if (part.generated) emit(SelectorOp.PseudoElement, part.generated)
      if (selector.relative && part.combinator)
        emit(relativeCombinatorOpcode[part.combinator])
      tests(part)
      if (!selector.relative && part.combinator) emit(combinatorOpcode[part.combinator])
    }
    const index = selectors.size / 64
    selectorIds.set(selector, index)
    const key = keyFor(selector.parts.at(-1)!)
    const ancestorWords: number[] = []
    for (let i = selector.parts.length - 1; i > 0 && ancestorWords.length < 8; i--) {
      const relation = selector.parts[i]!.combinator
      if (relation !== ' ' && relation !== '>') break
      const feature = keyFor(selector.parts[i - 1]!)
      if (feature && typeof feature[1] === 'string')
        ancestorWords.push(feature[0], atom(feature[1]))
    }
    while (ancestorWords.length < 8) ancestorWords.push(0)
    selectors.words(
      instructions.size / 20,
      code.size / 20,
      key?.[0] ?? 0,
      typeof key?.[1] === 'string' ? atom(key[1]) : (key?.[1] ?? 0),
      selector.specificity.ids,
      selector.specificity.classes,
      selector.specificity.tags,
      0,
      ...ancestorWords,
    )
    instructions.write(code.bytes())
    return index
  }

  const ir = compileStyleRules([source], (name, value) => block([[name, value]]))
  const guards = section(Section.SupportsGuards)
  function guard(kind: Section, index: number, condition: number) {
    if (condition) guards.words(kind, index, condition)
  }
  const supports = section(Section.Supports)
  for (const program of ir.supportsPrograms) {
    supports.words(program.length)
    for (const instruction of program)
      supports.words(instruction.feature, instruction.atom)
  }
  const layers = section(Section.Layers)
  const layerIds = new Map<Layer, number>([[ir.root, 0]])
  function collectLayers(parent: Layer) {
    const parentId = layerIds.get(parent)!
    for (const [name, child] of parent.children) {
      layerIds.set(child, layers.size / 8 + 1)
      layers.words(parentId, typeof name === 'string' ? atom(decodeIdentifier(name)) : 0)
      collectLayers(child)
    }
  }
  collectLayers(ir.root)

  const rules = section(Section.Rules)
  if (options.selectors) {
    const empty = block([])
    for (const selector of options.selectors)
      rules.words(selectorId(selector), empty, 0, 0, 0, 0, 0)
  }
  for (const rule of ir.rules) {
    guard(Section.Rules, rules.size / 28, rule.supports)
    rules.words(
      selectorId(rule.selector),
      block(rule.declarations, rule.important),
      layerIds.get(rule.layer)!,
      rule.media ?? 0,
      rule.container ?? 0,
      rule.declarationOrder,
      Number(rule.important) | (Number(rule.starting) << 1),
    )
  }
  const conditions = section(Section.Conditions)
  const programs = section(Section.Programs)
  for (const condition of ir.conditions) {
    const compiled = compileCSSQueryPayload(condition.kind, condition.prelude, atom)
    const { first, count } = tokenRange(
      condition.prelude ? generate(condition.prelude) : '',
    )
    conditions.words(
      condition.kind === 'media' ? 1 : 2,
      condition.parent ?? 0,
      first,
      count,
      0,
      programs.size,
      compiled.byteLength,
    )
    programs.write(compiled)
  }

  const keyframes = section(Section.Keyframes)
  const frames = section(Section.Frames)
  if (options.keyframes?.length) {
    keyframes.words(atom('keyframes'), 0, 0, 0, options.keyframes.length)
    for (const frame of options.keyframes) {
      frames.double(frame.offset)
      frames.words(block(frame.declarations))
    }
  }
  for (const [name, entries] of ir.animations)
    for (const animation of entries) {
      guard(Section.Keyframes, keyframes.size / 20, animation.supports)
      keyframes.words(
        atom(name),
        layerIds.get(animation.layer)!,
        animation.media ?? 0,
        frames.size / 12,
        animation.frames.length,
      )
      for (const frame of animation.frames) {
        frames.double(frame.offset)
        frames.words(block(frame.declarations))
      }
    }

  const properties = section(Section.Properties)
  for (const { name, registration, supports } of ir.registrations) {
    const grammar = registration.syntax
      ? definitionSyntax.generate(registration.syntax)
      : '*'
    const syntax = compileCSSPropertySyntax(grammar, registration.initial)
    if (syntax === undefined) continue
    const { first, count } = tokenRange(registration.initial ?? '')
    guard(Section.Properties, properties.size / 20, supports)
    properties.words(
      atom(name),
      atom(syntax),
      Number(registration.inherits) | (Number(registration.initial !== undefined) << 1),
      first,
      count,
    )
  }

  const fontFaces = section(Section.FontFaces)
  const fontData = section(Section.FontData)
  for (const { family, source } of ir.fontFaces) {
    fontFaces.words(atom(family), fontData.size, source.byteLength)
    fontData.write(source)
    fontData.align()
  }

  const present = Array.from(sections).filter(([, data]) => data.size)
  const output = new Bytes()
  output.words(PCSS_MAGIC, PCSS_VERSION, fingerprint, present.length)
  let offset = 16 + present.length * 12
  for (const [kind, data] of present) {
    output.words(kind, offset, data.size)
    offset += data.size
  }
  for (const [, data] of present) output.write(data.bytes())
  return output.bytes()
}
