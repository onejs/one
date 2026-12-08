import { parse, type ParseOptions } from 'css-tree'

export function parseCss(source: string, options: ParseOptions) {
  try {
    return parse(source, options)
  } catch (error) {
    if (!(error instanceof Error) || error.name !== 'SyntaxError') throw error
  }
}
