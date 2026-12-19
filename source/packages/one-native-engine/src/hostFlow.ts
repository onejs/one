import { basename } from 'node:path'
import { resolveFlowSyntax, stripFlowSource } from '@one/bundler/flow-syntax'
import type { LoadedModule } from '@one/bundler'

// a module id is a host path, so either separator
export const nativeFlowSource =
  /[\\/]node_modules[\\/](react-native|@react-native[\\/](?:js-polyfills|virtualized-lists))[\\/].*\.js$/

export function nativeFlowTransform(require: NodeJS.Require, fallback?: NodeJS.Require) {
  let flow: ReturnType<typeof resolveFlowSyntax>
  try {
    flow = resolveFlowSyntax(require)
  } catch (error) {
    if (!fallback) throw error
    flow = resolveFlowSyntax(fallback)
  }
  let generate: ((source: string, path: string) => string) | undefined
  return (source: string, path: string) => {
    const edited = stripFlowSource(flow.parser, source, () => {
      if (!generate) {
        const { FlowParser } = flow.reactNative(
          '@react-native/codegen/lib/parsers/flow/parser',
        )
        const { generateViewConfig } = flow.reactNative(
          '@react-native/codegen/lib/generators/RNCodegen',
        )
        const parser = new FlowParser()
        generate = (code, filename) =>
          generateViewConfig({
            schema: parser.parseString(code),
            libraryName: basename(filename).replace(/NativeComponent\.js$/, ''),
          })
      }
      return generate(source, path)
    })
    return {
      contents: edited.toString(),
      map: edited
        .generateMap({ source: path, includeContent: true, hires: 'boundary' })
        .toString(),
      loader: 'jsx',
    } satisfies Pick<LoadedModule, 'contents' | 'map' | 'loader'>
  }
}
