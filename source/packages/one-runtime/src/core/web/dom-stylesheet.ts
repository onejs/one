import {
  generate,
  parse,
  tokenize,
  tokenTypes,
  type CssNode,
  type Selector,
} from 'css-tree'
import { decodeIdentifier } from './css-identifiers'
import {
  compileCondition,
  QueryFeature,
  type QueryInstruction,
} from './css-query-compiler'
import { readPropertyRegistration } from './dom-theme'
import {
  attributeOperators,
  GeneratedPseudo,
  pseudoStates,
  type DOMDeclaration,
} from './pcssContract'

type SimpleSelector = {
  tag?: string
  ids: string[]
  classes: string[]
  root: boolean
  scope?: boolean
  edges?: number
  filters?: { kind: 'match' | 'not' | 'has'; selectors: readonly StyleSelector[] }[]
  attributes?: { name: string; operator: number; value: string; caseFlag: string }[]
  states?: number
  generated?: GeneratedPseudo
  empty?: boolean
  // each :lang() as its comma-joined language ranges
  langs?: string[]
  nth?: { a: number; b: number; last: boolean; type: boolean; of: StyleSelector[] }[]
}
type SelectorPart = SimpleSelector & { combinator?: '>' | ' ' | '+' | '~' }
type Specificity = { ids: number; classes: number; tags: number }
type StyleSelector = {
  parts: SelectorPart[]
  specificity: Specificity
  nesting: boolean
  relative: boolean
}
const FIRST_CHILD = 1
const LAST_CHILD = 2
const treePseudos = new Map([
  ['before', GeneratedPseudo.Before],
  ['after', GeneratedPseudo.After],
  ['marker', GeneratedPseudo.Marker],
  ['placeholder', GeneratedPseudo.Placeholder],
  ['selection', GeneratedPseudo.Selection],
  ['first-letter', GeneratedPseudo.FirstLetter],
  ['-webkit-slider-thumb', GeneratedPseudo.SliderThumb],
  ['-webkit-slider-runnable-track', GeneratedPseudo.SliderTrack],
])
type Layer = { children: Map<string | symbol, Layer> }
type Rule = {
  selector: StyleSelector
  layer: Layer
  declarationOrder: number
  declarations: DOMDeclaration[]
  important: boolean
  starting: boolean
  media?: number
  container?: number
  supports: number
}
type Keyframe = { offset: number; declarations: readonly DOMDeclaration[] }
type KeyframesRule = {
  layer: Layer
  media?: number
  supports: number
  frames: readonly Keyframe[]
}

function compareSpecificity(a: Specificity, b: Specificity) {
  return a.ids - b.ids || a.classes - b.classes || a.tags - b.tags
}

function compileSelector(
  selector: Selector,
  parents?: readonly StyleSelector[],
  implicitParent = false,
  context: 'rule' | 'logical' | 'relative' | 'inside-has' = 'rule',
): StyleSelector | undefined {
  const parts: SelectorPart[] = []
  const specificity = { ids: 0, classes: 0, tags: 0 }
  let part: SelectorPart = { ids: [], classes: [], root: false }
  let nesting = false
  const insideHas = context === 'relative' || context === 'inside-has'
  const logicalContext = insideHas ? 'inside-has' : 'logical'
  function addFilter(
    target: SelectorPart,
    name: string,
    selectors: readonly StyleSelector[],
  ) {
    let max: Specificity | undefined
    for (const selector of selectors) {
      nesting ||= selector.nesting
      if (!max || compareSpecificity(selector.specificity, max) > 0)
        max = selector.specificity
    }
    if (!max) return false
    if (name !== 'where') {
      specificity.ids += max.ids
      specificity.classes += max.classes
      specificity.tags += max.tags
    }
    const kind = name === 'not' || name === 'has' ? name : 'match'
    ;(target.filters ??= []).push({ kind, selectors })
    return true
  }
  for (const node of selector.children) {
    if (
      part.generated &&
      // a slider's parts are pressed and hovered with their input
      !(
        part.generated >= GeneratedPseudo.SliderThumb &&
        node.type === 'PseudoClassSelector' &&
        /^(active|hover)$/i.test(decodeIdentifier(node.name))
      )
    )
      return
    if (node.type === 'PseudoClassSelector' || node.type === 'PseudoElementSelector') {
      const name = decodeIdentifier(node.name).toLowerCase()
      const pseudo = treePseudos.get(name)
      if (
        pseudo &&
        (node.type === 'PseudoElementSelector' ||
          pseudo <= GeneratedPseudo.After ||
          pseudo === GeneratedPseudo.FirstLetter)
      ) {
        if (node.children || context !== 'rule') return
        part.generated = pseudo
        specificity.tags++
        continue
      }
    }
    switch (node.type) {
      case 'NestingSelector':
        if (!parents || !addFilter(part, 'is', parents)) return
        nesting = true
        break
      case 'ClassSelector':
        part.classes.push(decodeIdentifier(node.name))
        specificity.classes++
        break
      case 'IdSelector':
        part.ids.push(decodeIdentifier(node.name))
        specificity.ids++
        break
      case 'TypeSelector':
        if (node.name.includes('|')) return
        if (node.name !== '*') {
          part.tag = decodeIdentifier(node.name)
          specificity.tags++
        }
        break
      case 'AttributeSelector': {
        if (node.name.name.includes('|')) return
        const caseFlag = node.flags?.toLowerCase() ?? ''
        if (caseFlag && caseFlag !== 'i' && caseFlag !== 's') return
        const operator = attributeOperators.indexOf(node.matcher ?? '')
        if (operator < 0) return
        const value =
          node.value?.type === 'Identifier'
            ? decodeIdentifier(node.value.name)
            : (node.value?.value ?? '')
        ;(part.attributes ??= []).push({
          name: decodeIdentifier(node.name.name),
          operator,
          value,
          caseFlag,
        })
        specificity.classes++
        break
      }
      case 'PseudoClassSelector': {
        const name = node.name.toLowerCase()
        if (name === 'scope' && !node.children) {
          part.scope = true
          specificity.classes++
          break
        }
        if (name === 'root' && !node.children) {
          part.root = true
          specificity.classes++
          break
        }
        if (!node.children) {
          const state = pseudoStates.findIndex((candidate) => name === candidate)
          if (state >= 0) {
            part.states = (part.states ?? 0) | (1 << state)
            specificity.classes++
            break
          }
          if (name === 'empty') {
            part.empty = true
            specificity.classes++
            break
          }
        }
        if (
          /^(nth-(?:last-)?(?:child|of-type)|(?:first|last|only)-of-type)$/.test(name)
        ) {
          const of: StyleSelector[] = []
          const type = name.endsWith('of-type')
          const last = name.includes('last')
          let a = 0
          let b = 1
          if (name.startsWith('nth-')) {
            const argument = node.children?.first
            if (argument?.type !== 'Nth') return
            const term = argument.nth
            if (term.type === 'Identifier') {
              const keyword = term.name.toLowerCase()
              if (keyword !== 'odd' && keyword !== 'even') return
              a = 2
              b = keyword === 'odd' ? 1 : 0
            } else {
              a = Number(term.a ?? 0)
              b = Number(term.b ?? 0)
              if (a !== (a | 0) || b !== (b | 0)) return
            }
            if (argument.selector) {
              if (type) return
              for (const candidate of argument.selector.children) {
                const selected =
                  candidate.type === 'Selector' &&
                  compileSelector(candidate, parents, false, logicalContext)
                if (!selected) return
                of.push(selected)
              }
              if (!of.length) return
              const max = of.reduce(
                (max, selected) =>
                  compareSpecificity(max, selected.specificity) >= 0
                    ? max
                    : selected.specificity,
                of[0]!.specificity,
              )
              specificity.ids += max.ids
              specificity.classes += max.classes
              specificity.tags += max.tags
              nesting ||= of.some((selected) => selected.nesting)
            }
          } else if (node.children) return
          const nth = (part.nth ??= [])
          nth.push({ a, b, last, type, of })
          if (name === 'only-of-type') nth.push({ a, b, last: true, type, of })
          specificity.classes++
          break
        }
        if (
          !node.children &&
          (name === 'first-child' || name === 'last-child' || name === 'only-child')
        ) {
          const edges =
            name === 'first-child'
              ? FIRST_CHILD
              : name === 'last-child'
                ? LAST_CHILD
                : FIRST_CHILD | LAST_CHILD
          part.edges = (part.edges ?? 0) | edges
          specificity.classes++
          break
        }
        if (name === 'lang') {
          const ranges: string[] = []
          node.children?.forEach((range) => {
            if (range.type === 'Identifier') ranges.push(range.name)
            else if (range.type === 'String') ranges.push(range.value)
          })
          if (!ranges.length) return
          ;(part.langs ??= []).push(ranges.join(','))
          specificity.classes++
          break
        }
        if (
          name === 'has' ? insideHas : name !== 'is' && name !== 'where' && name !== 'not'
        )
          return
        const list = node.children?.first
        if (list?.type !== 'SelectorList') return
        const selectors: StyleSelector[] = []
        for (const candidate of list.children) {
          const compiled =
            candidate.type === 'Selector' &&
            compileSelector(
              candidate,
              parents,
              false,
              name === 'has' ? 'relative' : logicalContext,
            )
          if (!compiled) {
            if (name === 'not') return
            if (
              name === 'has' &&
              (candidate.type !== 'Selector' ||
                candidate.children.some(
                  (node) =>
                    node.type === 'PseudoElementSelector' ||
                    (node.type === 'PseudoClassSelector' &&
                      /^(has|before|after|first-line|first-letter)$/i.test(
                        decodeIdentifier(node.name),
                      )),
                ))
            )
              return
            continue
          }
          selectors.push(compiled)
        }
        if (!addFilter(part, name, selectors)) return
        break
      }
      case 'Combinator':
        if (
          node.name !== ' ' &&
          node.name !== '>' &&
          node.name !== '+' &&
          node.name !== '~'
        )
          return
        parts.push(part)
        part = { ids: [], classes: [], root: false, combinator: node.name }
        break
      default:
        return
    }
  }
  if (parents && implicitParent && !nesting) {
    if (selector.children.first?.type === 'Combinator') {
      if (!addFilter(parts[0]!, 'is', parents)) return
    } else {
      const scope = { ids: [], classes: [], root: false }
      if (!addFilter(scope, 'is', parents)) return
      const first = parts[0] ?? part
      first.combinator = ' '
      parts.unshift(scope)
    }
  }
  parts.push(part)
  const relative = context === 'relative'
  if (selector.children.first?.type === 'Combinator') {
    if (relative) parts.shift()
    else if (!parents || !implicitParent) return
  }
  if (relative) parts[0]!.combinator ??= ' '
  return { parts, specificity, nesting, relative }
}

export function* styleBlockItems(nodes: Iterable<CssNode>): Generator<CssNode> {
  const { LeftCurlyBracket, RightCurlyBracket, Semicolon } = tokenTypes
  for (const node of nodes) {
    if (node.type !== 'Raw') {
      yield node
      continue
    }
    // css-tree recognizes nesting only when a style block item begins with &.
    let depth = 0
    let end = 0
    let invalid = false
    tokenize(node.value, (type, _, offset) => {
      if (end || invalid) return
      if (type === LeftCurlyBracket) depth++
      else if (type === RightCurlyBracket && --depth === 0) end = offset
      else if (depth === 0 && type === Semicolon) invalid = true
    })
    const rule = end ? parse(node.value.slice(0, end), { parseValue: false }) : undefined
    if (rule?.type !== 'StyleSheet' || rule.children.first?.type !== 'Rule') {
      yield node
      continue
    }
    yield rule.children.first
    const remaining = node.value.slice(end).trim()
    if (!remaining) continue
    const block = parse('{' + remaining + '}', { context: 'block', parseValue: false })
    if (block.type === 'Block') yield* styleBlockItems(block.children)
  }
}

function declarationName(property: string) {
  if (property.startsWith('--')) return decodeIdentifier(property)
  return decodeIdentifier(property)
    .toLowerCase()
    .replace(/-([a-z])/g, (_, letter: string) => letter.toUpperCase())
}

export function compileDOMSelectorList(source: string) {
  const tree = parse(source, { context: 'selectorList' })
  if (tree.type !== 'SelectorList' || !tree.children.size) return
  const selectors: StyleSelector[] = []
  for (const item of tree.children) {
    const selector = item.type === 'Selector' && compileSelector(item)
    if (!selector) return
    selectors.push(selector)
  }
  return selectors
}

export function compileStyleRules(
  sources: readonly string[],
  supportsDeclaration: (name: string, value: string) => number,
) {
  const rules: Rule[] = []
  const registrations: {
    name: string
    registration: NonNullable<ReturnType<typeof readPropertyRegistration>>['registration']
    supports: number
  }[] = []
  const fontFaces: { family: string; source: Uint8Array }[] = []
  const animations = new Map<string, KeyframesRule[]>()
  const conditions: {
    kind: 'media' | 'container'
    prelude: CssNode | null
    parent?: number
  }[] = []
  const supportsPrograms: QueryInstruction[][] = []
  const root: Layer = { children: new Map() }
  let declarationOrder = 0
  function addLayer(parent: Layer, name: string | symbol) {
    const path = typeof name === 'string' ? name.split('.') : [name]
    for (const segment of path) {
      let layer = parent.children.get(segment)
      if (!layer) {
        layer = { children: new Map() }
        parent.children.set(segment, layer)
      }
      parent = layer
    }
    return parent
  }
  function readSupports(prelude: CssNode | null, parent: number) {
    if (prelude?.type !== 'AtrulePrelude' || prelude.children.size !== 1) return
    const condition = prelude.children.first
    if (condition?.type !== 'Condition') return
    const term = (feature: QueryFeature, atom = 0): QueryInstruction => ({
      feature,
      atom,
      comparison: 0,
      unit: 0,
      value: 0,
    })
    const program: QueryInstruction[] = []
    if (parent) program.push(term(QueryFeature.True, parent))
    compileCondition(
      condition,
      (node) => {
        if (node.type === 'SupportsDeclaration') {
          const { property, value } = node.declaration
          return [
            term(
              QueryFeature.Style,
              supportsDeclaration(declarationName(property), generate(value).trim()),
            ),
          ]
        }
        const selector =
          node.type === 'FeatureFunction' &&
          node.feature.toLowerCase() === 'selector' &&
          node.value?.type === 'Selector' &&
          compileSelector(node.value)
        return [term(selector ? QueryFeature.True : QueryFeature.False)]
      },
      program,
    )
    if (parent) program.push(term(QueryFeature.And))
    return supportsPrograms.push(program)
  }
  function readMedia(node: Extract<CssNode, { type: 'Atrule' }>, parent?: number) {
    if (!node.block) return
    return conditions.push({ kind: 'media', prelude: node.prelude, parent })
  }
  function readContainer(node: Extract<CssNode, { type: 'Atrule' }>, parent?: number) {
    if (node.prelude?.type !== 'AtrulePrelude' || !node.block) return
    const [first, second, extra] = node.prelude.children
    if (!first || extra) return
    const condition = first.type === 'Identifier' ? second : first
    if (condition?.type !== 'Condition') return
    return conditions.push({ kind: 'container', prelude: node.prelude, parent })
  }
  function readStyleRule(
    node: Extract<CssNode, { type: 'Rule' }>,
    layer: Layer,
    media: number | undefined,
    container: number | undefined,
    supports: number,
    starting: boolean,
    parents?: readonly StyleSelector[],
  ) {
    if (node.prelude.type !== 'SelectorList') return
    const selectors: StyleSelector[] = []
    for (const candidate of node.prelude.children) {
      if (candidate.type !== 'Selector') continue
      const selector = compileSelector(candidate, parents, true)
      if (!selector) continue
      selectors.push(selector)
    }
    if (selectors.length)
      readDeclarations(
        node.block.children,
        selectors,
        layer,
        media,
        container,
        supports,
        starting,
      )
  }
  function readDeclarations(
    nodes: Iterable<CssNode>,
    selectors: readonly StyleSelector[],
    layer: Layer,
    media: number | undefined,
    container: number | undefined,
    supports: number,
    starting: boolean,
  ) {
    let normal: DOMDeclaration[] = []
    let important: DOMDeclaration[] = []
    function flush() {
      for (const selector of selectors) {
        if (normal.length)
          rules.push({
            selector,
            layer,
            declarationOrder,
            declarations: normal,
            important: false,
            starting,
            media,
            container,
            supports,
          })
        if (important.length)
          rules.push({
            selector,
            layer,
            declarationOrder,
            declarations: important,
            important: true,
            starting,
            media,
            container,
            supports,
          })
      }
      normal = []
      important = []
      declarationOrder++
    }
    for (const node of styleBlockItems(nodes)) {
      if (node.type === 'Rule') {
        flush()
        readStyleRule(node, layer, media, container, supports, starting, selectors)
      }
      if (node.type === 'Atrule' && node.block) {
        if (node.name.toLowerCase() === 'media') {
          const nested = readMedia(node, media)
          if (nested !== undefined) {
            flush()
            readDeclarations(
              node.block.children,
              selectors,
              layer,
              nested,
              container,
              supports,
              starting,
            )
          }
        } else if (node.name.toLowerCase() === 'container') {
          const nested = readContainer(node, container)
          if (nested) {
            flush()
            readDeclarations(
              node.block.children,
              selectors,
              layer,
              media,
              nested,
              supports,
              starting,
            )
          }
        } else if (node.name.toLowerCase() === 'supports') {
          const nested = readSupports(node.prelude, supports)
          if (nested) {
            flush()
            readDeclarations(
              node.block.children,
              selectors,
              layer,
              media,
              container,
              nested,
              starting,
            )
          }
        } else if (node.name.toLowerCase() === 'starting-style' && !node.prelude) {
          flush()
          readDeclarations(
            node.block.children,
            selectors,
            layer,
            media,
            container,
            supports,
            true,
          )
        }
      }
      if (node.type !== 'Declaration') continue
      const name = declarationName(node.property)
      const value = generate(node.value).trim()
      if (!value && !name.startsWith('--')) continue
      ;(node.important ? important : normal).push([name, value])
    }
    flush()
  }
  function readFontFace(block: Extract<CssNode, { type: 'Block' }>) {
    let family = ''
    let source: Uint8Array | undefined
    for (const node of block.children) {
      if (node.type !== 'Declaration' || node.important) continue
      const name = declarationName(node.property)
      if (name !== 'fontFamily' && name !== 'src') continue
      const value = parse(generate(node.value), { context: 'value' })
      if (value.type !== 'Value') continue
      if (name === 'fontFamily') {
        const parts = Array.from(value.children)
        const first = parts[0]
        if (first?.type === 'String' && parts.length === 1) family = first.value
        else if (parts.length && parts.every((part) => part.type === 'Identifier'))
          family = parts.map((part) => decodeIdentifier(part.name)).join(' ')
      } else {
        for (const part of value.children) {
          if (part.type !== 'Url') continue
          const encoded = /^data:[^,]*;base64,([\da-z+/]+={0,2})$/i.exec(part.value)?.[1]
          if (
            !encoded ||
            encoded.length % 4 === 1 ||
            (encoded.includes('=') && encoded.length % 4)
          )
            continue
          source = Uint8Array.from(atob(encoded), (byte) => byte.charCodeAt(0))
          break
        }
      }
    }
    if (family && source?.length) fontFaces.push({ family, source })
  }
  function readKeyframes(
    node: Extract<CssNode, { type: 'Atrule' }>,
    layer: Layer,
    media: number | undefined,
    supports: number,
  ) {
    if (node.prelude?.type !== 'AtrulePrelude' || !node.block) return
    const candidate = node.prelude.children.first
    if (!candidate || node.prelude.children.size !== 1) return
    const name =
      candidate.type === 'Identifier'
        ? decodeIdentifier(candidate.name)
        : candidate.type === 'String'
          ? candidate.value
          : undefined
    if (name === undefined) return
    const frames: Keyframe[] = []
    for (const frame of node.block.children) {
      if (frame.type !== 'Rule') continue
      const offsets = generate(frame.prelude)
        .split(',')
        .map((selector) => {
          const value = selector.trim().toLowerCase()
          if (value === 'from') return 0
          if (value === 'to') return 1
          if (/^[+-]?(?:\d*\.\d+|\d+)(?:e[+-]?\d+)?%$/.test(value))
            return Number(value.slice(0, -1)) / 100
          return NaN
        })
      if (offsets.some((offset) => !(offset >= 0 && offset <= 1))) continue
      const declarations: DOMDeclaration[] = []
      for (const declaration of frame.block.children) {
        if (declaration.type !== 'Declaration' || declaration.important) continue
        const property = declarationName(declaration.property)
        const value = generate(declaration.value).trim()
        if (value || property.startsWith('--')) declarations.push([property, value])
      }
      for (const offset of offsets) frames.push({ offset, declarations })
    }
    frames.sort((a, b) => a.offset - b.offset)
    const rule = { layer, media, supports, frames }
    const named = animations.get(name)
    if (named) named.push(rule)
    else animations.set(name, [rule])
  }
  function readRules(
    nodes: Iterable<CssNode>,
    layer: Layer,
    media: number | undefined,
    container: number | undefined,
    supports: number,
    starting = false,
  ) {
    for (const node of nodes) {
      if (node.type === 'Atrule') {
        const name = node.name.toLowerCase()
        if (name === 'layer') {
          const names = node.prelude ? generate(node.prelude).split(',') : []
          const layers = names.map((name) => addLayer(layer, name.trim()))
          if (node.block)
            readRules(
              node.block.children,
              layers[0] ?? addLayer(layer, Symbol()),
              media,
              container,
              supports,
              starting,
            )
        }
        if (name === 'media') {
          const nested = readMedia(node, media)
          if (nested !== undefined && node.block)
            readRules(node.block.children, layer, nested, container, supports, starting)
        }
        if (name === 'container') {
          const nested = readContainer(node, container)
          if (nested && node.block)
            readRules(node.block.children, layer, media, nested, supports, starting)
        }
        if (name === 'supports' && node.block) {
          const nested = readSupports(node.prelude, supports)
          if (nested)
            readRules(node.block.children, layer, media, container, nested, starting)
        }
        if (name === 'starting-style' && !node.prelude && node.block)
          readRules(node.block.children, layer, media, container, supports, true)
        if (name === 'property' && !container && media === undefined) {
          const entry = readPropertyRegistration(node)
          if (entry) registrations.push({ ...entry, supports })
        }
        if (name === 'keyframes' && !container)
          readKeyframes(node, layer, media, supports)
        if (
          name === 'font-face' &&
          !media &&
          !container &&
          !supports &&
          node.block &&
          !node.prelude
        )
          readFontFace(node.block)
      }
      if (node.type === 'Rule')
        readStyleRule(node, layer, media, container, supports, starting)
    }
  }
  for (const source of sources) {
    const parsed = parse(source, { parseValue: false })
    if (parsed.type === 'StyleSheet')
      readRules(parsed.children, root, undefined, undefined, 0)
  }
  return {
    rules,
    root,
    conditions,
    registrations,
    animations,
    supportsPrograms,
    fontFaces,
  }
}
