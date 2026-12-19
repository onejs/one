// copies our oxc fork (react compiler plus parser, one threadless wasm) into the framework,
// so an app installs no per-platform binary. build the fork first:
//   cd napi/transform-react && pnpm run build-wasip1
//   bun packages/one-bundler/scripts/vendor-oxc.ts <oxc checkout>
import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { cpSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { brotliCompressSync, constants } from 'node:zlib'

const checkout = process.argv[2]
if (!checkout) throw new Error('usage: vendor-oxc.ts <oxc checkout>')
const oxc = resolve(checkout)
const binding = join(oxc, 'napi/transform-react')
const parser = join(oxc, 'napi/parser/src-js')
const out = resolve(import.meta.dirname, '../vendor/oxc')

const git = (...args: string[]) =>
  execFileSync('git', ['-C', oxc, ...args], {
    encoding: 'utf8',
    windowsHide: true,
  }).trim()
if (git('status', '--porcelain', '--', 'napi', 'crates', 'Cargo.lock'))
  throw new Error('commit the oxc checkout before vendoring it')

rmSync(out, { recursive: true, force: true })
mkdirSync(join(out, 'generated/visit'), { recursive: true })
mkdirSync(join(out, 'visit'), { recursive: true })

const localTypes = (path: string, types: string) =>
  readFileSync(path, 'utf8').replaceAll('"@oxc-project/types"', JSON.stringify(types))

writeFileSync(
  join(out, 'oxc.wasm.br'),
  brotliCompressSync(readFileSync(join(binding, 'transform-react.wasm32-wasip1.wasm')), {
    params: { [constants.BROTLI_PARAM_QUALITY]: 11 },
  }),
)
cpSync(join(oxc, 'npm/oxc-types/types.d.ts'), join(out, 'types.d.ts'))
writeFileSync(
  join(out, 'binding.d.ts'),
  localTypes(join(binding, 'index.d.ts'), './types'),
)
cpSync(join(parser, 'visit/visitor.js'), join(out, 'visit/visitor.js'))
for (const file of ['keys.js', 'type_ids.js', 'walk.js'])
  cpSync(join(parser, 'generated/visit', file), join(out, 'generated/visit', file))
for (const file of ['visitor.d.ts', 'walk.d.ts'])
  writeFileSync(
    join(out, 'generated/visit', file),
    localTypes(join(parser, 'generated/visit', file), '../../types'),
  )
writeFileSync(
  join(out, 'generated/visit/keys.d.ts'),
  'declare const keys: Readonly<Record<string, readonly string[]>>\nexport default keys\n',
)

// emnapi implements node-api in javascript for the wasm; bundle the versions the fork pins
const emnapi = (name: string, from = binding) => {
  const entry = Bun.resolveSync(`@emnapi/${name}`, from)
  const manifest = JSON.parse(
    readFileSync(join(dirname(entry), '..', 'package.json'), 'utf8'),
  )
  return {
    entry,
    version: String(manifest.version),
    license: join(dirname(entry), '..', 'LICENSE'),
  }
}
const core = emnapi('core')
const runtime = emnapi('runtime')
const wasiThreads = emnapi('wasi-threads', dirname(core.entry))
const work = join(tmpdir(), `one-vendor-oxc-${process.pid}`)
mkdirSync(work, { recursive: true })
writeFileSync(
  join(work, 'emnapi.ts'),
  `export { instantiateNapiModuleSync } from ${JSON.stringify(core.entry)}
export { getDefaultContext } from ${JSON.stringify(runtime.entry)}
export { asyncWork, tsfn } from ${JSON.stringify(Bun.resolveSync('@emnapi/core/plugins', binding))}
`,
)
const built = await Bun.build({
  entrypoints: [join(work, 'emnapi.ts')],
  target: 'bun',
  format: 'esm',
  minify: true,
  banner: `// @emnapi/core ${core.version} and @emnapi/runtime ${runtime.version}, MIT, with tslib, 0BSD`,
})
if (!built.success) throw new AggregateError(built.logs, 'emnapi bundle failed')
writeFileSync(join(out, 'emnapi.js'), await built.outputs[0].text())
writeFileSync(
  join(out, 'emnapi.d.ts'),
  `export function instantiateNapiModuleSync(
  wasm: BufferSource | WebAssembly.Module,
  options: {
    context: unknown
    asyncWorkPoolSize: number
    plugins: unknown[]
    wasi: {
      wasiImport: Record<string, (...args: never[]) => number | void>
      initialize(instance: { exports: Record<string, unknown> }): void
    }
    overwriteImports(imports: Record<string, Record<string, unknown>>): Record<string, Record<string, unknown>>
    beforeInit(source: { instance: WebAssembly.Instance }): void
  },
): { napiModule: { exports: any } }
export function getDefaultContext(): unknown
export const asyncWork: unknown
export const tsfn: unknown
`,
)
rmSync(work, { recursive: true, force: true })

const licenses = join(out, 'licenses')
mkdirSync(licenses)
cpSync(join(oxc, 'LICENSE'), join(licenses, 'oxc.txt'))
for (const [name, { license }] of Object.entries({
  core,
  runtime,
  'wasi-threads': wasiThreads,
})) {
  cpSync(license, join(licenses, `emnapi-${name}.txt`))
}
const tslib = Bun.resolveSync('tslib/package.json', dirname(core.entry))
cpSync(join(dirname(tslib), 'LICENSE.txt'), join(licenses, 'tslib.txt'))

const files: Record<string, string> = {}
for (const file of new Bun.Glob('**/*').scanSync(out).toArray().sort())
  files[file] = createHash('sha256')
    .update(readFileSync(join(out, file)))
    .digest('hex')
writeFileSync(
  join(out, 'receipt.json'),
  JSON.stringify(
    {
      oxc: {
        repository: 'https://github.com/natew/oxc',
        commit: git('rev-parse', 'HEAD'),
      },
      emnapi: { core: core.version, runtime: runtime.version },
      files,
    },
    null,
    2,
  ) + '\n',
)
console.log(`vendored oxc ${files['oxc.wasm.br'].slice(0, 12)} into ${out}`)
