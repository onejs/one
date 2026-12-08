import type { compileDOMSelector, compileStylesheetRecords } from './pcss-compile'
type NativeCssCompiler = {
  compileStylesheetRecords: typeof compileStylesheetRecords
  compileDOMSelector: typeof compileDOMSelector
}
let registered: NativeCssCompiler | null = null
export function setNativeCssCompiler(compiler: NativeCssCompiler) {
  registered = compiler
}
declare function require(id: string): NativeCssCompiler
export function getNativeCssCompiler(): NativeCssCompiler {
  if (registered) return registered
  if (process.env.PEACH_RUNTIME_CSS_COMPILER === '0')
    throw new Error('runtime css compiler omitted')
  return require('./pcss-compile')
}
