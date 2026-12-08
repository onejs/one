import { ident, lexer, definitionSyntax, tokenize, tokenTypes } from 'css-tree'

enum RegistrationType {
  Literal,
  Length,
  Number,
  Percentage,
  LengthPercentage,
  Color,
  Image,
  Url,
  Integer,
  Angle,
  Time,
  Resolution,
  TransformFunction,
  TransformList,
  CustomIdent,
}
enum RegistrationRepeat {
  Once,
  Space,
  Comma,
}
const types = new Map([
  ['length', RegistrationType.Length],
  ['number', RegistrationType.Number],
  ['percentage', RegistrationType.Percentage],
  ['length-percentage', RegistrationType.LengthPercentage],
  ['color', RegistrationType.Color],
  ['image', RegistrationType.Image],
  ['url', RegistrationType.Url],
  ['integer', RegistrationType.Integer],
  ['angle', RegistrationType.Angle],
  ['time', RegistrationType.Time],
  ['resolution', RegistrationType.Resolution],
  ['transform-function', RegistrationType.TransformFunction],
  ['transform-list', RegistrationType.TransformList],
  ['custom-ident', RegistrationType.CustomIdent],
])
export const registrationTypeNames = [...types.keys()]
const relativeUnits = new Set([
  'cap',
  'ch',
  'em',
  'ex',
  'ic',
  'lh',
  'rcap',
  'rch',
  'rem',
  'rex',
  'ric',
  'rlh',
  'cqw',
  'cqh',
  'cqi',
  'cqb',
  'cqmin',
  'cqmax',
])
const dependentFunctions = new Set(['var', 'attr', 'if', 'light-dark'])
const wide = new Set(['initial', 'inherit', 'unset', 'revert', 'revert-layer', 'default'])

function independentInitial(source: string) {
  if (wide.has(source.toLowerCase())) return false
  const closers: number[] = []
  let valid = true
  tokenize(source, (type, start, end) => {
    if (!valid) return
    switch (type) {
      case tokenTypes.Function:
        if (
          dependentFunctions.has(ident.decode(source.slice(start, end - 1)).toLowerCase())
        )
          valid = false
        closers.push(tokenTypes.RightParenthesis)
        break
      case tokenTypes.LeftParenthesis:
        closers.push(tokenTypes.RightParenthesis)
        break
      case tokenTypes.LeftSquareBracket:
        closers.push(tokenTypes.RightSquareBracket)
        break
      case tokenTypes.LeftCurlyBracket:
        closers.push(tokenTypes.RightCurlyBracket)
        break
      case tokenTypes.RightParenthesis:
      case tokenTypes.RightSquareBracket:
      case tokenTypes.RightCurlyBracket:
        valid = closers.pop() === type
        break
      case tokenTypes.BadString:
      case tokenTypes.BadUrl:
        valid = false
        break
      case tokenTypes.Semicolon:
        valid = closers.length > 0
        break
      case tokenTypes.Delim:
        valid = closers.length > 0 || source[start] !== '!'
        break
      case tokenTypes.Ident:
        valid = ident.decode(source.slice(start, end)).toLowerCase() !== 'currentcolor'
        break
      case tokenTypes.Dimension: {
        const unit = /^[+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?(.*)$/i.exec(
          source.slice(start, end),
        )?.[1]
        valid = !unit || !relativeUnits.has(ident.decode(unit).toLowerCase())
        break
      }
    }
  })
  return valid && closers.length === 0
}

// a registration grammar is valid only over the types the spec allows
export function parsePropertySyntax(grammar: string, initial: string) {
  try {
    const syntax = definitionSyntax.parse(grammar)
    let allowed = true
    definitionSyntax.walk(syntax, (node) => {
      if ((node.type === 'Type' && !types.has(node.name)) || node.type === 'Property')
        allowed = false
    })
    return allowed && lexer.match(syntax, initial).matched ? syntax : undefined
  } catch (error) {
    if (
      !(error instanceof Error) ||
      (error.name !== 'SyntaxError' && error.name !== 'SyntaxReferenceError')
    )
      throw error
  }
}

// the first two bytes of each entry are the type and repetition ordinals
export function compileCSSPropertySyntax(grammar: string, initial: string | undefined) {
  if (grammar === '*') return '*'
  if (!initial || !independentInitial(initial)) return
  const alternatives: string[] = []
  const syntax = parsePropertySyntax(grammar, initial)
  if (
    !syntax ||
    syntax.explicit ||
    (syntax.terms.length > 1 && syntax.combinator !== '|')
  )
    return
  for (const term of syntax.terms) {
    const component = term.type === 'Multiplier' ? term.term : term
    let repeat = RegistrationRepeat.Once
    if (term.type === 'Multiplier') {
      if (term.min !== 1 || term.max !== 0) return
      repeat = term.comma ? RegistrationRepeat.Comma : RegistrationRepeat.Space
    }
    let type: RegistrationType | undefined
    let literal = ''
    if (
      component.type === 'Keyword' &&
      term.type !== 'Multiplier' &&
      !wide.has(component.name.toLowerCase())
    ) {
      type = RegistrationType.Literal
      literal = ident.decode(component.name)
    } else if (component.type === 'Type' && !component.opts) {
      type = types.get(component.name)
      if (repeat !== RegistrationRepeat.Once && type === RegistrationType.TransformList)
        return
    }
    if (type === undefined) return
    alternatives.push(String.fromCharCode(65 + type, 48 + repeat) + literal)
  }
  if (alternatives.length) return alternatives.join(String.fromCharCode(0))
}
