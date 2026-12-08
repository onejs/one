// css-tree's published types cover the barrel only; the native pack imports
// the parser, generator, tokenizer and lexer as subpaths so the bundle can
// drop the property tables. css-property-types is the pack's generated
// registrable-type table.
declare module 'css-property-types' {
  export const types: Record<string, string>
  export const units: Record<string, string[]>
}

declare module 'css-tree/parser' {
  export { parse as default } from 'css-tree'
}

declare module 'css-tree/generator' {
  export { generate as default } from 'css-tree'
}

declare module 'css-tree/walker' {
  export { walk as default } from 'css-tree'
}

declare module 'css-tree/tokenizer' {
  export { tokenize, tokenTypes } from 'css-tree'
}

declare module 'css-tree/utils' {
  export { ident, string, url } from 'css-tree'
}

declare module 'css-tree/definition-syntax' {
  import type { DefinitionSyntax } from 'css-tree'
  export const parse: DefinitionSyntax['parse']
  export const generate: DefinitionSyntax['generate']
  export const walk: DefinitionSyntax['walk']
  export const SyntaxError: DefinitionSyntax['SyntaxError']
}

declare module 'css-tree/lexer' {
  import type { Syntax, SyntaxConfig } from 'css-tree'
  export class Lexer {
    constructor(
      config: SyntaxConfig,
      syntax: Pick<Syntax, 'tokenize' | 'parse' | 'generate' | 'walk'>,
    )
  }
}
