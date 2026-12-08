import { types, units } from 'css-property-types'
import * as definitionSyntax from 'css-tree/definition-syntax'
// the css-tree entry for the native pack: the parser and the registration-grammar lexer,
// without the property tables, which only the registrable types of @property need.
import generate from 'css-tree/generator'
import { Lexer } from 'css-tree/lexer'
import parse from 'css-tree/parser'
import { tokenize, tokenTypes } from 'css-tree/tokenizer'
import { ident, string, url } from 'css-tree/utils'
import walk from 'css-tree/walker'

const lexer = new Lexer(
  {
    generic: true,
    cssWideKeywords: ['initial', 'inherit', 'unset', 'revert', 'revert-layer'],
    units,
    types,
    atrules: {},
    properties: {},
    node: {},
  },
  { tokenize, parse, generate, walk },
)

export {
  definitionSyntax,
  generate,
  ident,
  lexer,
  parse,
  string,
  tokenize,
  tokenTypes,
  url,
}
