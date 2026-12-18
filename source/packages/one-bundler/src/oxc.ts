import { readFileSync } from 'node:fs'
import { brotliDecompressSync } from 'node:zlib'
import {
  asyncWork,
  getDefaultContext,
  instantiateNapiModuleSync,
  tsfn,
} from '../vendor/oxc/emnapi.js'
import { walkProgram } from '../vendor/oxc/generated/visit/walk.js'
import {
  addVisitorToCompiled,
  createCompiledVisitor,
  finalizeCompiledVisitor,
  initCompiledVisitor,
} from '../vendor/oxc/visit/visitor.js'
import { frameworkFile } from './frameworkFiles'
import type {
  Comment,
  EcmaScriptModule,
  OxcError,
  ParserOptions,
  TransformOptions,
  TransformResult,
} from '../vendor/oxc/binding'
import type { VisitorObject } from '../vendor/oxc/generated/visit/visitor'
import type { Program } from '../vendor/oxc/types'

// the binding's own Span shadows the ast's, as in oxc-parser
export type {
  Comment,
  DynamicImport,
  EcmaScriptModule,
  ErrorLabel,
  ExportExportName,
  ExportImportName,
  ExportLocalName,
  ImportName,
  OxcError,
  ParserOptions,
  Span,
  StaticExport,
  StaticExportEntry,
  StaticImport,
  StaticImportEntry,
  TransformOptions,
  TransformResult,
  ValueSpan,
} from '../vendor/oxc/binding'
export type * from '../vendor/oxc/types'
export type { VisitorObject }
export { default as visitorKeys } from '../vendor/oxc/generated/visit/keys.js'

const compiled: Parameters<typeof walkProgram>[1] = createCompiledVisitor()

export class Visitor {
  #compiled: Parameters<typeof walkProgram>[1] | undefined

  constructor(visitor: VisitorObject) {
    try {
      addVisitorToCompiled(visitor)
      if (finalizeCompiledVisitor()) {
        // oxc pools the enter/exit pairs. nested walks need their own callbacks.
        this.#compiled = compiled.map((pair) =>
          pair && typeof pair === 'object' ? { ...pair } : pair,
        )
      }
    } finally {
      initCompiledVisitor()
    }
  }

  visit(program: Program) {
    if (this.#compiled) walkProgram(program, this.#compiled)
  }
}

type Binding = {
  parseSync(
    filename: string,
    source: string,
    options?: ParserOptions,
  ): {
    program: string
    module: EcmaScriptModule
    comments: Comment[]
    errors: OxcError[]
  }
  transformSync(
    filename: string,
    source: string,
    options?: TransformOptions,
  ): TransformResult
}

export type ParseResult = {
  readonly program: Program
  module: EcmaScriptModule
  comments: Comment[]
  errors: OxcError[]
}

let binding: Binding | undefined
let compiledModule: WebAssembly.Module | undefined

export const oxcWasmPath = frameworkFile('packages/one-bundler/vendor/oxc/oxc.wasm.br')

export function getOxcModule() {
  return (compiledModule ??= new WebAssembly.Module(
    brotliDecompressSync(readFileSync(oxcWasmPath)),
  ))
}

export function initializeOxc(module: WebAssembly.Module) {
  compiler(module)
}

function compiler(module?: WebAssembly.Module): Binding {
  if (binding) return binding
  // the fork's threadless wasm; its wasi needs only randomness, a clock, stderr and exit
  const memory = new WebAssembly.Memory({ initial: 4000, maximum: 65536 })
  const bytes = (at: number, length: number) => new Uint8Array(memory.buffer, at, length)
  const view = () => new DataView(memory.buffer)
  const wasiImport = {
    random_get(at: number, length: number) {
      for (let offset = 0; offset < length; offset += 65536)
        crypto.getRandomValues(bytes(at + offset, Math.min(65536, length - offset)))
      return 0
    },
    environ_sizes_get(count: number, size: number) {
      view().setUint32(count, 0, true)
      view().setUint32(size, 0, true)
      return 0
    },
    environ_get() {
      return 0
    },
    clock_time_get(clock: number, _precision: bigint, at: number) {
      const nanoseconds =
        clock === 0
          ? BigInt(Date.now()) * 1_000_000n
          : BigInt(Math.round(performance.now() * 1_000_000))
      view().setBigUint64(at, nanoseconds, true)
      return 0
    },
    fd_write(fd: number, iovs: number, count: number, written: number) {
      let total = 0
      for (let index = 0; index < count; index++) {
        const at = view().getUint32(iovs + index * 8, true),
          length = view().getUint32(iovs + index * 8 + 4, true)
        ;(fd === 1 ? process.stdout : process.stderr).write(bytes(at, length).slice())
        total += length
      }
      view().setUint32(written, total, true)
      return 0
    },
    proc_exit(code: number) {
      throw new Error(`oxc exited with code ${code}`)
    },
  }

  const { napiModule } = instantiateNapiModuleSync(module ?? getOxcModule(), {
    context: getDefaultContext(),
    asyncWorkPoolSize: 0,
    plugins: [asyncWork, tsfn],
    wasi: {
      wasiImport,
      initialize(instance) {
        const initialize = instance.exports._initialize
        if (typeof initialize === 'function') initialize()
      },
    },
    overwriteImports(imports) {
      imports.env = { ...imports.env, ...imports.napi, ...imports.emnapi, memory }
      return imports
    },
    beforeInit({ instance }) {
      for (const [name, register] of Object.entries(instance.exports))
        if (name.startsWith('__napi_register__') && typeof register === 'function')
          register()
    },
  })
  const initialized: Binding = napiModule.exports
  binding = initialized
  return initialized
}

// mirrors oxc-parser's wrap: the ast crosses as json, with bigint and regexp literals fixed after
export function parseSync(
  filename: string,
  source: string,
  options?: ParserOptions,
): ParseResult {
  const result = compiler().parseSync(filename, source, options)
  const errors = result.errors
  let program: Program | undefined
  let module: EcmaScriptModule | undefined
  let comments: Comment[] | undefined
  return {
    get program() {
      if (!program) {
        const parsed: { node: Program; fixes: (string | number)[][] } = JSON.parse(
          result.program,
        )
        for (const path of parsed.fixes) {
          let node: unknown = parsed.node
          for (const key of path)
            node = node && typeof node === 'object' ? Reflect.get(node, key) : undefined
          if (!node || typeof node !== 'object') continue
          if ('bigint' in node && typeof node.bigint === 'string')
            Reflect.set(node, 'value', BigInt(node.bigint))
          else if ('regex' in node && node.regex && typeof node.regex === 'object')
            try {
              Reflect.set(
                node,
                'value',
                RegExp(
                  Reflect.get(node.regex, 'pattern'),
                  Reflect.get(node.regex, 'flags'),
                ),
              )
            } catch {
              // a pattern this runtime cannot compile keeps a null value, as in oxc-parser
              Reflect.set(node, 'value', null)
            }
        }
        program = parsed.node
      }
      return program
    },
    get module() {
      return (module ??= result.module)
    },
    get comments() {
      return (comments ??= result.comments)
    },
    errors,
  }
}

export function transformSync(
  ...args: Parameters<Binding['transformSync']>
): TransformResult {
  return compiler().transformSync(...args)
}

// each of oxc's messages after the line and column of its first label, as bun places its own
export function oxcErrorText(code: string, errors: readonly OxcError[]) {
  return errors
    .map(({ message, labels }) => {
      const start = labels[0]?.start
      if (start === undefined) return message
      const before = code.slice(0, start)
      return `${before.split('\n').length}:${start - before.lastIndexOf('\n')} ${message}`
    })
    .join('\n')
}
