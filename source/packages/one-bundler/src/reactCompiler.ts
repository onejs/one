import { join, relative } from 'node:path'
import { leavesFolder, posixSeparators } from '@one/host-paths'
import { frameworkFile } from './frameworkFiles'
import { mapMaybePromise } from './maybePromise'
import { scannedModuleInputs, type scanModuleInput } from './moduleSyntax'
import { oxcErrorText, oxcWasmPath } from './oxc'
import { compileReact, runOxcInBackground } from './oxcWorker'
import { restoreReactCompilerTypes } from './reactCompilerTypes'
import { composeSourceMaps } from './sourceMap'
import { replaceModuleSource } from './sourceSyntax'
import { transformCache } from './transformCache'
import type { OneProjectOptions } from './projectOptions'
import type { CompilerPlugin } from './types'

const frameworkSource = posixSeparators(frameworkFile('packages/one-v3/src/'))

type ReactCompilerDiagnostic = {
  offset: number
  message: string
  hint?: string
}

export function reactCompiler(
  root: string,
  options: OneProjectOptions,
  target: 'web' | 'ios' | 'android' | 'macos' | 'linux' | 'windows',
  report?: (path: string, diagnostic: ReactCompilerDiagnostic) => void,
): CompilerPlugin {
  let cachedNativeCompiler: ReturnType<typeof transformCache> | undefined
  const releaseOutput = target === 'ios' ? process.env.PEACH_CLOSURE_OUT : undefined
  const compiler = options.react?.compiler ?? true
  const platform = target === 'web' ? 'web' : 'native'
  const filter =
    compiler && typeof compiler === 'object' && !(compiler instanceof RegExp)
      ? compiler[platform]
      : compiler
  const pattern = filter instanceof RegExp ? new RegExp(filter) : undefined
  const include =
    !filter || (typeof filter === 'string' && filter !== platform)
      ? () => false
      : typeof filter === 'function'
        ? (path: string) => filter(path, target === 'web' ? 'client' : target)
        : pattern
          ? (path: string) => {
              pattern.lastIndex = 0
              return pattern.test(path)
            }
          : (path: string, code: string) =>
              /\.tsx?$/.test(path) &&
              !path.includes('node_modules') &&
              // One's own components render as written, as they do from node_modules;
              // their memo caches would be a page's largest share of its framework bytes
              !(platform === 'web' && path.startsWith(frameworkSource)) &&
              !path.includes('+api.') &&
              !code.startsWith('// disable-compiler')
  return {
    name: 'one:react-compiler',
    transform: {
      filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
      run(module, path, environment, kind) {
        const { contents } = module
        // widget views are data One reads outside a render (platform/widgets/view.ts),
        // where the compiler's memo cache has no component to belong to
        if (
          kind !== 'file' ||
          typeof contents !== 'string' ||
          environment.consumer !== 'client' ||
          !include(posixSeparators(path), contents) ||
          contents.includes('<one-widget-')
        )
          return
        const finish = (
          result: ReturnType<typeof compileReact>,
          filename = path,
          readMap = () => module.map,
        ) => {
          // the compiler's labels count utf-8 bytes
          const sourceBytes = Buffer.from(contents)
          const offset = (bytes: number) =>
            sourceBytes.subarray(0, bytes).toString().length
          if (report && result.errors.length) {
            for (const error of result.errors) {
              const label = error.labels[0]
              report(path, {
                offset: offset(label?.start ?? 0),
                message: error.message,
                hint:
                  label?.message && label.message !== error.message
                    ? label.message
                    : undefined,
              })
            }
          }
          if (result.fatal) {
            if (report) return
            throw new Error(
              oxcErrorText(
                contents,
                result.errors.map((error) => ({
                  ...error,
                  labels: error.labels.map((label) => ({
                    ...label,
                    start: offset(label.start),
                  })),
                })),
              ),
            )
          }
          let compiledCode = result.code
          let compiledMap = result.map && JSON.stringify(result.map)
          // oxc drops function-body type annotations when memoizing; restore them for Bun AoT
          if (
            !report &&
            target !== 'web' &&
            environment.mode === 'production' &&
            result.map &&
            /\.tsx?$/.test(path) &&
            compiledCode.includes('react/compiler-runtime')
          ) {
            const restored = restoreReactCompilerTypes(
              filename,
              contents,
              compiledCode,
              result.map,
            )
            if (restored) {
              compiledCode = restored.code
              compiledMap = composeSourceMaps(restored.map, compiledMap)
            }
          }
          return replaceModuleSource(module, compiledCode, () => {
            const map = readMap()
            if (!compiledMap) return map
            return composeSourceMaps(compiledMap, map)
          })
        }
        if (target === 'ios' && environment.mode === 'production' && !report) {
          let map = module.map
          const projectPath = relative(root, path)
          const inputMap:
            | { file?: string; sourceRoot?: string; sources: string[] }
            | undefined = releaseOutput && map ? JSON.parse(map) : undefined
          const portable =
            releaseOutput &&
            !leavesFolder(projectPath) &&
            (!map ||
              (inputMap &&
                !inputMap.sourceRoot &&
                inputMap.sources.length === 1 &&
                inputMap.sources[0] === path))
          const filename = portable ? projectPath : path
          if (portable && inputMap) {
            inputMap.sources = [filename]
            if (inputMap.file === path) inputMap.file = filename
            map = JSON.stringify(inputMap)
          }
          return (cachedNativeCompiler ??= transformCache(
            root,
            'react-compiler',
            [
              oxcWasmPath,
              frameworkFile('packages/one-bundler/src/reactCompilerTypes.ts'),
            ],
            releaseOutput ? join(releaseOutput, 'compiler-cache') : undefined,
          ))(filename, { contents, map }, target, () =>
            finish(compileReact(filename, contents), filename, () => map),
          ).then((result) => {
            if (!result) return
            let resultMap = result.map
            if (portable && resultMap) {
              const sourceMap = JSON.parse(resultMap)
              sourceMap.sources = [path]
              if (sourceMap.file === filename) sourceMap.file = path
              resultMap = JSON.stringify(sourceMap)
            }
            return { ...module, ...result, map: resultMap }
          })
        }
        const replace = (
          result: ReturnType<typeof compileReact>,
          input?: ReturnType<typeof scanModuleInput>,
        ) => {
          const output = finish(result)
          if (!output) return
          if (input) {
            scannedModuleInputs.set(output, {
              contents: output.contents,
              loader: output.loader,
              input,
            })
          }
          return output
        }
        if (target === 'web' && !report) {
          return mapMaybePromise(
            runOxcInBackground({
              operation: 'react',
              args: [
                path,
                contents,
                environment.name === 'web' ? `module.${module.loader}` : undefined,
              ],
            }),
            ({ result, input }) => replace(result, input),
          )
        }
        return replace(compileReact(path, contents, Boolean(report)))
      },
    },
  }
}
