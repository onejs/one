import { generate, ident, tokenize, tokenTypes, type CssNode } from 'css-tree'
import { parsePropertySyntax } from './css-property-compiler'
type PropertyRegistration = {
  inherits: boolean
  initial: string | undefined
  syntax: ReturnType<typeof parsePropertySyntax> | undefined
}
const variableName = /^--[\w\u0080-\uFFFF-]+$/

export function readPropertyRegistration(node: Extract<CssNode, { type: 'Atrule' }>) {
  const name = node.prelude && ident.decode(generate(node.prelude).trim())
  if (!name || !variableName.test(name) || !node.block) return
  let grammar: string | undefined
  let inherits: boolean | undefined
  let initial: string | undefined
  for (const descriptor of node.block.children) {
    if (descriptor.type !== 'Declaration' || descriptor.important) continue
    const value = generate(descriptor.value).trim()
    switch (descriptor.property.toLowerCase()) {
      case 'inherits':
        if (/^(true|false)$/i.test(value)) inherits = value.toLowerCase() === 'true'
        break
      case 'syntax': {
        const match = /^(['"])([^'"]*)\1$/.exec(value)
        if (match) grammar = match[2]?.trim()
        break
      }
      case 'initial-value':
        if (validVariableValue(value)) initial = value
        break
    }
  }
  if (!grammar || inherits === undefined) return
  let syntax: PropertyRegistration['syntax']
  if (grammar !== '*') {
    if (
      !initial ||
      /\b(?:var|if)\(|^(?:initial|inherit|unset|revert(?:-layer)?)$/i.test(initial)
    )
      return
    syntax = parsePropertySyntax(grammar, initial)
    if (!syntax) return
  }
  const registration: PropertyRegistration = { inherits, initial, syntax }
  return { name, registration }
}

function validVariableValue(source: string): boolean {
  const closers: number[] = []
  let valid = true
  tokenize(source, (type, start) => {
    if (!valid) return
    switch (type) {
      case tokenTypes.Function:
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
    }
  })
  return valid
}
