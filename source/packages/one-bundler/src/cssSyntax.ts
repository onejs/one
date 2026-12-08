type IdentifierSpan = readonly [start: number, end: number, name: string]
type DeclarationSpan = readonly [
  property: string,
  start: number,
  valueStart: number,
  valueEnd: number,
  identifiers: readonly IdentifierSpan[],
  grammar: 0 | 1 | 2 | 3,
]
type RuleSpan = readonly [start: number, end: number, declarationsOnly: boolean]
type SyntaxSpan = readonly [start: number, kind: 0 | 1 | 2 | 3, name: string]
type SyntaxDiagnostic = readonly [line: number, column: number, message: string]

export type StylesheetAnalysis = readonly [
  declarations: readonly DeclarationSpan[],
  rules: readonly RuleSpan[],
  joinable: boolean,
  syntax: readonly SyntaxSpan[],
  diagnostics: readonly SyntaxDiagnostic[],
]

let scanner: Bun.Transpiler | undefined

export function scanStylesheet(contents: string): StylesheetAnalysis {
  scanner ??= new Bun.Transpiler()
  return Reflect.apply(scanner.scan, scanner, [contents, 'css'])
}

export function webSchemeColors(source: string) {
  return source
}
