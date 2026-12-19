import { generate, ident, type CssNode } from 'css-tree'
import {
  encodeCSSQueries,
  instruction,
  QueryComparison,
  QueryDomain,
  QueryFeature,
  QueryUnit,
  type CSSRuleQuery,
  type QueryInstruction,
} from './css-query-encode'

export {
  encodeCSSQueries,
  instruction,
  QueryComparison,
  QueryDomain,
  QueryFeature,
  QueryUnit,
  type CSSRuleQuery,
  type QueryInstruction,
}
type Intern = (text: string) => number

const comparisons = new Map<string, QueryComparison>([
  ['=', QueryComparison.Equal],
  ['<', QueryComparison.Less],
  ['<=', QueryComparison.LessEqual],
  ['>', QueryComparison.Greater],
  ['>=', QueryComparison.GreaterEqual],
])
const inverse = new Map([
  ['=', '='],
  ['<', '>'],
  ['<=', '>='],
  ['>', '<'],
  ['>=', '<='],
])
const dimensions = new Map([
  ['width', QueryFeature.Width],
  ['height', QueryFeature.Height],
  ['inline-size', QueryFeature.InlineSize],
  ['block-size', QueryFeature.BlockSize],
  ['aspect-ratio', QueryFeature.AspectRatio],
  ['resolution', QueryFeature.Resolution],
])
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
const pixels = new Map([
  ['px', 1],
  ['in', 96],
  ['cm', 96 / 2.54],
  ['mm', 96 / 25.4],
  ['q', 96 / 101.6],
  ['pt', 96 / 72],
  ['pc', 16],
])
const dotsPerPixel = new Map([
  ['dppx', 1],
  ['x', 1],
  ['dpi', 1 / 96],
  ['dpcm', 2.54 / 96],
])

function featureName(node: CssNode | null | undefined) {
  return node?.type === 'Identifier' ? ident.decode(node.name).toLowerCase() : undefined
}

function sizeOperand(
  feature: QueryFeature,
  comparison: QueryComparison,
  node: CssNode,
): QueryInstruction | undefined {
  if (feature === QueryFeature.AspectRatio) {
    const left = node.type === 'Ratio' ? node.left : node
    const right = node.type === 'Ratio' ? node.right : undefined
    if (left.type !== 'Number' || (right && right.type !== 'Number')) return
    const numerator = Number(left.value)
    const denominator = right ? Number(right.value) : 1
    if (numerator < 0 || denominator <= 0) return
    const value = numerator / denominator
    if (Number.isFinite(value)) return instruction(feature, comparison, value)
    return
  }
  if (
    node.type === 'Number' &&
    Number(node.value) === 0 &&
    feature !== QueryFeature.Resolution
  )
    return instruction(feature, comparison)
  if (node.type !== 'Dimension') return
  const value = Number(node.value)
  if (!Number.isFinite(value)) return
  const unit = ident.decode(node.unit).toLowerCase()
  if (feature !== QueryFeature.Resolution) {
    if (unit === 'em') return instruction(feature, comparison, value, QueryUnit.Em)
    if (unit === 'rem') return instruction(feature, comparison, value, QueryUnit.Rem)
  }
  const multiplier = (feature === QueryFeature.Resolution ? dotsPerPixel : pixels).get(
    unit,
  )
  if (multiplier !== undefined && Number.isFinite(value * multiplier))
    return instruction(feature, comparison, value * multiplier)
}

function dimension(name: string | undefined, container: boolean) {
  if (!name) return
  const feature = dimensions.get(name)
  if (
    container
      ? feature === QueryFeature.Resolution
      : feature === QueryFeature.InlineSize || feature === QueryFeature.BlockSize
  )
    return
  return feature
}

function sizeRange(node: Extract<CssNode, { type: 'FeatureRange' }>, container: boolean) {
  const { left, leftComparison, middle, rightComparison, right } = node
  if (!right) {
    const first = dimension(featureName(left), container)
    const feature = first ?? dimension(featureName(middle), container)
    const operator = first === undefined ? inverse.get(leftComparison) : leftComparison
    const comparison = operator && comparisons.get(operator)
    if (feature === undefined || typeof comparison !== 'number') return
    const test = sizeOperand(feature, comparison, first === undefined ? left : middle)
    return test && [test]
  }
  const feature = dimension(featureName(middle), container)
  if (
    feature === undefined ||
    !rightComparison ||
    leftComparison === '=' ||
    leftComparison[0] !== rightComparison[0]
  )
    return
  const reverse = inverse.get(leftComparison)
  const lower = reverse && comparisons.get(reverse)
  const upper = comparisons.get(rightComparison)
  if (typeof lower !== 'number' || upper === undefined) return
  const a = sizeOperand(feature, lower, left)
  const b = sizeOperand(feature, upper, right)
  if (a && b) return [a, b, instruction(QueryFeature.And)]
}

function sizeFeature(node: CssNode, container: boolean): QueryInstruction[] | undefined {
  if (node.type === 'FeatureRange') return sizeRange(node, container)
  if (node.type !== 'Feature') return
  const name = ident.decode(node.name).toLowerCase()
  const preference = preferences.get(name)
  if (preference && (!container || preference.feature === QueryFeature.Orientation)) {
    if (!node.value) return [instruction(preference.feature)]
    const value = featureName(node.value)
    const ordinal = value === undefined ? -1 : preference.values.indexOf(value)
    if (ordinal >= 0)
      return [instruction(preference.feature, QueryComparison.Equal, ordinal)]
    return
  }
  const comparison = name.startsWith('min-')
    ? QueryComparison.GreaterEqual
    : name.startsWith('max-')
      ? QueryComparison.LessEqual
      : QueryComparison.Equal
  const feature = dimension(
    comparison === QueryComparison.Equal ? name : name.slice(4),
    container,
  )
  if (feature === undefined) return
  if (!node.value)
    return comparison === QueryComparison.Equal ? [instruction(feature)] : undefined
  const test = sizeOperand(feature, comparison, node.value)
  if (test) return [test]
}

function styleFeature(node: CssNode, intern: Intern) {
  if (
    node.type !== 'FeatureFunction' ||
    ident.decode(node.feature).toLowerCase() !== 'style'
  )
    return
  const value = node.value
  if (!value || (value.type === 'Declaration' && value.important)) return
  const name = ident.decode(
    value.type === 'Declaration' ? value.property : generate(value).trim(),
  )
  if (!/^--[\w\u0080-\uFFFF-]+$/.test(name)) return
  const atom = intern(name)
  return value.type === 'Declaration'
    ? instruction(
        QueryFeature.Style,
        QueryComparison.Equal,
        intern(generate(value.value).trim()),
        QueryUnit.Number,
        atom,
      )
    : instruction(QueryFeature.Style, QueryComparison.Boolean, 0, QueryUnit.Number, atom)
}

export function compileCondition(
  node: CssNode,
  feature: (node: CssNode) => QueryInstruction[] | undefined,
  output: QueryInstruction[],
) {
  if (node.type !== 'Condition') {
    output.push(...(feature(node) ?? [instruction(QueryFeature.Unknown)]))
    return
  }
  const children = Array.from(node.children)
  const [first, second] = children
  if (!first) {
    output.push(instruction(QueryFeature.Unknown))
    return
  }
  const op = featureName(second)
  if (children.length === 1) {
    compileCondition(first, feature, output)
  } else if (featureName(first) === 'not' && children.length === 2 && second) {
    compileCondition(second, feature, output)
    output.push(instruction(QueryFeature.Not))
  } else if (
    (op === 'and' || op === 'or') &&
    children.length % 2 &&
    children.every((child, index) => index % 2 === 0 || featureName(child) === op)
  ) {
    compileCondition(first, feature, output)
    for (let i = 2; i < children.length; i += 2) {
      compileCondition(children[i]!, feature, output)
      output.push(instruction(op === 'and' ? QueryFeature.And : QueryFeature.Or))
    }
  } else {
    output.push(instruction(QueryFeature.Unknown))
  }
}

export function compileCSSMedia(prelude: CssNode | null): QueryInstruction[] | undefined {
  if (prelude?.type !== 'AtrulePrelude') return
  return compileCSSMediaList(prelude.children.first)
}

export function compileCSSMediaList(list: CssNode | null | undefined) {
  if (list?.type !== 'MediaQueryList') return
  // an empty list matches all media; a list of only invalid queries matches none
  if (list.children.isEmpty) return [instruction(QueryFeature.True)]
  const output: QueryInstruction[] = []
  for (const query of list.children) {
    if (query.type !== 'MediaQuery') continue
    const mediaType = query.mediaType && ident.decode(query.mediaType).toLowerCase()
    if (mediaType && ['only', 'not', 'and', 'or', 'layer'].includes(mediaType)) continue
    const another = output.length !== 0
    if (mediaType && mediaType !== 'all' && mediaType !== 'screen') {
      output.push(instruction(QueryFeature.False))
    } else if (query.condition) {
      compileCondition(query.condition, (node) => sizeFeature(node, false), output)
    } else {
      output.push(instruction(QueryFeature.True))
    }
    if (query.modifier?.toLowerCase() === 'not')
      output.push(instruction(QueryFeature.Not))
    if (another) output.push(instruction(QueryFeature.Or))
  }
  if (!output.length) output.push(instruction(QueryFeature.False))
  return output
}

export function compileCSSContainer(prelude: CssNode | null, intern: Intern) {
  if (prelude?.type !== 'AtrulePrelude') return
  const [first, second, extra] = prelude.children
  if (!first || extra) return
  const name = first.type === 'Identifier' ? intern(ident.decode(first.name)) : 0
  const condition = first.type === 'Identifier' ? second : first
  if (condition?.type !== 'Condition') return
  const code: QueryInstruction[] = []
  compileCondition(
    condition,
    (node) => {
      const style = styleFeature(node, intern)
      return style ? [style] : sizeFeature(node, true)
    },
    code,
  )
  return { name, code }
}

export function compileCSSQueryPayload(
  kind: 'media' | 'container',
  prelude: CssNode | null,
  intern: Intern,
) {
  const condition =
    kind === 'media'
      ? { name: 0, code: compileCSSMedia(prelude) }
      : compileCSSContainer(prelude, intern)
  return encodeCSSQueries([
    {
      domain: kind === 'media' ? QueryDomain.Media : QueryDomain.Container,
      parent: 0,
      name: condition?.name ?? 0,
      code: condition?.code ?? [instruction(QueryFeature.Unknown)],
    },
  ])
}
