import type {
  compileDOMSelector,
  compileStylesheetRecords,
  parseMediaQueryWithCssTree,
} from './pcss-compile'
export type NativeCssCompiler = {
  compileStylesheetRecords: typeof compileStylesheetRecords
  compileDOMSelector: typeof compileDOMSelector
  parseMediaQueryWithCssTree?: typeof parseMediaQueryWithCssTree
}
let registered: NativeCssCompiler | null = null
export function setNativeCssCompiler(compiler: NativeCssCompiler) {
  registered = compiler
}
export function getRegisteredNativeCssCompiler(): NativeCssCompiler | null {
  return registered
}
declare function require(id: string): NativeCssCompiler
export function getNativeCssCompiler(): NativeCssCompiler {
  if (registered) return registered
  if (process.env.PEACH_RUNTIME_CSS_COMPILER === '0')
    throw new Error('runtime css compiler omitted')
  return require('./pcss-compile')
}
