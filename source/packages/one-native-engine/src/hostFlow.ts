import { basename } from 'node:path'
import { resolveFlowSyntax, stripFlowSource } from '@one/bundler/flow-syntax'
import type { LoadedModule } from '@one/bundler'

const reactNativeSource =
  /\/node_modules\/(react-native|@react-native\/(?:js-polyfills|virtualized-lists))\/.*\.js$/

export const nativeFlowSource = /\/node_modules\/.*\.js$/

// react native's own files are flow throughout, and any other package says so in its header
export const hasFlowSyntax = (source: string, path: string) =>
  reactNativeSource.test(path) || /@flow\b/.test(source)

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
