// capture semantic names before minification erases them; bind them to delivered bytes.
import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { readFileSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

export interface CanvasKitAotBindings {
  imports: [string, string][]
  exports: [string, string][]
}

const sha = (bytes: Uint8Array | string) =>
  createHash('sha256').update(bytes).digest('hex')
export function canvasKitAotContractPath(glue: string): string {
  assert(glue.endsWith('.js'), 'AOT glue must be a JavaScript file')
  return glue.replace(/\.js$/, '.aot.json')
}

export function captureCanvasKitAotBindings(
  glue: string,
  wasm: Uint8Array<ArrayBuffer>,
): CanvasKitAotBindings {
  const object =
    /function getWasmImports\(\)\{(?:assignWasmImports\(\);)?return\{([A-Za-z_$][\w$]*):wasmImports\}\}/.exec(
      glue,
    )
  const table = /\bwasmImports=\{([^}]*)\}/.exec(glue)
  assert(object && table, 'glue has no emscripten import table')
  const functions = new Set(
    WebAssembly.Module.imports(new WebAssembly.Module(wasm))
      .filter((item) => item.kind === 'function')
      .map((item) => `${item.module}\0${item.name}`),
  )
  const imports: [string, string][] = table[1]
    .split(',')
    .map((entry): [string, string] => {
      const match = /^([A-Za-z_$][\w$]*):([A-Za-z_$][\w$]*)$/.exec(entry)
      assert(match, 'unsupported emscripten import binding')
      return [`${object[1]}\0${match[1]}`, match[2]]
    })
    .filter(([name]) => functions.has(name))
  const exports: [string, string][] = []
  for (const match of glue.matchAll(
    /([A-Za-z_$][\w$]*)=(?:Module\["[\w$]+"\]=)?wasmExports\["([\w$]+)"\]/g,
  ))
    exports.push([match[2], match[1]])
  assert(exports.length, 'glue has no emscripten export bindings')
  return { imports, exports }
}

// emscripten emits first-call wrappers after awaiting the instance. bind the
// actual functions there so even a table populated before run sees their identity.
export function bindThreadedWasmExports(glue: string): string {
  const ready = /var wasmExports\s*=\s*await createWasm\(\);/.exec(glue)
  const wrapper =
    /var ([\w$]+\s*=\s*(?:Module\["[\w$]+"\]\s*=\s*)?)\(?([a\d, ]*?)\)?\s*=>\s*\(\1(wasmExports\["[\w$]+"\])\)\(\2\);/g
  assert(
    ready && glue.search(wrapper) > ready.index,
    'expected wrappers after createWasm',
  )
  const bound = glue.replace(wrapper, 'var $1$3;')
  assert(!/=>\s*\([^()]*=\s*wasmExports\[/.test(bound), 'unbound threaded wasm export')
  return bound
}

export function assertCanvasKitAotBindings(
  bindings: CanvasKitAotBindings,
  wasm: Uint8Array<ArrayBuffer>,
): void {
  const module = new WebAssembly.Module(wasm)
  const functions = WebAssembly.Module.imports(module).filter(
    (i) => i.kind === 'function',
  )
  const imports = new Map(bindings.imports)
  assert.equal(imports.size, bindings.imports.length, 'duplicate glue imports')
  assert.equal(functions.length, imports.size, 'glue import count differs from wasm')
  assert(
    functions.every((i) => imports.has(`${i.module}\0${i.name}`)),
    'glue does not import what wasm does',
  )
  const exports = WebAssembly.Module.exports(module)
  assert(
    bindings.exports.every(([name]) => exports.some((e) => e.name === name)),
    'glue names an export wasm lacks',
  )
}

export function readCanvasKitAotBindings(
  gluePath: string,
  wasm: Uint8Array<ArrayBuffer>,
): CanvasKitAotBindings {
  const value: unknown = JSON.parse(
    readFileSync(canvasKitAotContractPath(gluePath), 'utf8'),
  )
  assert(
    value && typeof value === 'object' && !Array.isArray(value),
    'invalid AOT contract',
  )
  const fields = new Map(Object.entries(value))
  assert.deepEqual([...fields.keys()].sort(), [
    'exports',
    'formatVersion',
    'imports',
    'javascriptSha256',
    'wasmSha256',
  ])
  assert.equal(fields.get('formatVersion'), 1, 'unsupported AOT contract')
  assert.equal(fields.get('wasmSha256'), sha(wasm), 'AOT contract wasm identity mismatch')
  assert.equal(
    fields.get('javascriptSha256'),
    sha(readFileSync(gluePath)),
    'AOT contract glue identity mismatch',
  )
  const entries = (name: string): [string, string][] => {
    const rows = fields.get(name)
    assert(Array.isArray(rows), 'invalid AOT bindings')
    return rows.map((row: unknown) => {
      assert(Array.isArray(row) && row.length === 2, 'invalid AOT binding')
      const [key, name] = row
      assert(
        typeof key === 'string' &&
          typeof name === 'string' &&
          /^[A-Za-z_$][\w$]*$/.test(name),
        'invalid AOT binding name',
      )
      return [key, name]
    })
  }
  const bindings = { imports: entries('imports'), exports: entries('exports') }
  assertCanvasKitAotBindings(bindings, wasm)
  return bindings
}

if (import.meta.main) {
  const args = process.argv.slice(2)
  const bindOnly = args[0] === '--bind-only'
  const [directory, basename] = bindOnly ? args.slice(1) : args
  assert(
    directory && basename,
    'usage: canvaskit-aot-contract.ts [--bind-only] <delivery> <main basename>',
  )
  const glue = join(directory, basename + '.js')
  const wasm = readFileSync(join(directory, basename + '.wasm'))
  const source = readFileSync(glue, 'utf8')
  const sharedMemory = WebAssembly.Module.imports(new WebAssembly.Module(wasm)).some(
    (item) => item.kind === 'memory',
  )
  const bindings = bindOnly ? undefined : captureCanvasKitAotBindings(source, wasm)
  if (bindings) assertCanvasKitAotBindings(bindings, wasm)
  if (sharedMemory) writeFileSync(glue, bindThreadedWasmExports(source))
  if (bindings) {
    execFileSync(
      process.execPath,
      [join(dirname(fileURLToPath(import.meta.url)), './minify-js.mjs'), glue],
      { stdio: 'inherit' },
    )
    writeFileSync(
      canvasKitAotContractPath(glue),
      JSON.stringify({
        formatVersion: 1,
        wasmSha256: sha(wasm),
        javascriptSha256: sha(readFileSync(glue)),
        ...bindings,
      }) + '\n',
    )
    readCanvasKitAotBindings(glue, wasm)
  }
}
