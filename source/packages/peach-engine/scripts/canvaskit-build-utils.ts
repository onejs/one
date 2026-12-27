import { execFileSync, spawn } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  copyFileSync,
  existsSync,
  mkdirSync,
  readFileSync,
  readdirSync,
  realpathSync,
  renameSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
export const read = (path: string) => readFileSync(path, 'utf8')
// resolve the canonical ~/builders root across Antigravity profile homes
// (~/.agy-profiles/<name> and ~/.gemini/agy-<name>) and symlinks so compiler
// -I flags and step caches never bust when profile and standard shells share a host.
export function resolveBuildersRoot(rawHome = homedir()): string {
  const hostHome = rawHome.includes('/.agy-profiles/')
    ? rawHome.split('/.agy-profiles/')[0]!
    : rawHome.includes('/.gemini/agy-')
      ? rawHome.split('/.gemini/agy-')[0]!
      : rawHome
  const preferred = join(hostHome, 'builders')
  const candidate = existsSync(preferred) ? preferred : join(rawHome, 'builders')
  if (existsSync(candidate)) {
    try {
      return realpathSync(candidate)
    } catch {
      return candidate
    }
  }
  return candidate
}
export const bytes = (path: string) => readFileSync(path)
export const sha = (data: string | Uint8Array) =>
  createHash('sha256').update(data).digest('hex')
// a build stopped mid-write leaves the previous record or none, never part of one
export const writeJson = (path: string, value: unknown) => {
  writeFileSync(`${path}.${process.pid}`, JSON.stringify(value, null, 2) + '\n')
  renameSync(`${path}.${process.pid}`, path)
}
export const capture = (args: string[], cwd?: string) =>
  execFileSync(args[0], args.slice(1), {
    cwd,
    encoding: 'utf8',
    maxBuffer: 128 * 1024 * 1024,
  })
export const run = (args: string[], cwd?: string) => {
  execFileSync(args[0], args.slice(1), { cwd, stdio: 'inherit' })
}
export function runAsync(args: string[], cwd?: string): Promise<void> {
  return new Promise((done, fail) => {
    const child = spawn(args[0], args.slice(1), { cwd, stdio: 'inherit' })
    child.once('error', fail)
    child.once('exit', (code, signal) => {
      if (code === 0) done()
      else
        fail(
          new Error(
            `${args[0]} failed (${signal ? `signal ${signal}` : `exit ${code}`})` +
              (args.includes('-o') ? ` writing ${args[args.indexOf('-o') + 1]}` : ''),
          ),
        )
    })
  })
}
const contentShas = new Map<string, { stamp: string; sha: string }>()
export function contentSha(path: string): string | null {
  if (!existsSync(path)) return null
  const { mtimeMs, size } = statSync(path)
  const stamp = `${mtimeMs}:${size}`
  const known = contentShas.get(path)
  if (known?.stamp === stamp) return known.sha
  const digest = sha(bytes(path))
  contentShas.set(path, { stamp, sha: digest })
  return digest
}
// cached link steps key on every build recipe and the emscripten release, so a
// flag edit in any recipe or an emsdk bump relinks instead of restoring stale output.
const recipeFile =
  /^(canvaskit-.*\.(ts|cc)|build-canvaskit.*\.sh|hidden-symbols\.ts|kotlin-.*\.(ts|js|mjs))$/
const recipeDigests = new Map<string, string>()
export function recipeSha(emcc: string): string {
  const cached = recipeDigests.get(emcc)
  if (cached) return cached
  const scripts = dirname(fileURLToPath(import.meta.url))
  const recipes = readdirSync(scripts)
    .filter((name) => recipeFile.test(name))
    .sort()
    .map((name) => [name, contentSha(join(scripts, name))])
  const digest = sha(
    JSON.stringify([recipes, read(join(dirname(emcc), 'emscripten-version.txt'))]),
  )
  recipeDigests.set(emcc, digest)
  return digest
}
export function prepareSideLink(cache: string, key: string, outputs: readonly string[]) {
  if (existsSync(cache)) {
    const {
      key: saved,
      outputs: hashes,
    }: { key?: string; outputs?: Record<string, string> } = JSON.parse(read(cache))
    if (
      saved === key &&
      hashes &&
      Object.keys(hashes).length === outputs.length &&
      outputs.every((path) => hashes[path] && hashes[path] === contentSha(path))
    )
      return
  }
  return () =>
    writeJson(cache, {
      key,
      outputs: Object.fromEntries(outputs.map((path) => [path, sha(bytes(path))])),
    })
}

export function buildJobs(): number {
  const raw = Number(
    process.env.JOBS ??
      process.env.CONTRAST_HEAVY_CPU_CORES ??
      process.env.TM_EXEC_CPU_CORES,
  )
  return Number.isInteger(raw) && raw > 0 ? raw : 4
}
export async function parallelLimit<T>(
  limit: number,
  items: readonly T[],
  fn: (item: T) => Promise<void>,
): Promise<void> {
  const workers = Math.max(1, Math.min(limit, items.length))
  let next = 0
  await Promise.all(
    Array.from({ length: workers }, async () => {
      while (next < items.length) {
        const index = next++
        await fn(items[index]!)
      }
    }),
  )
}
// a compile whose argv and every file its last depfile named still hash the same
// restores that compile's object; anything else compiles and records anew.
function prepareCompile(
  args: string[],
  cwd: string,
  cache: string,
  inputSha = contentSha,
) {
  const output = resolve(cwd, args[args.indexOf('-o') + 1])
  const entry = join(cache, sha(output))
  const key = sha(JSON.stringify([cwd, args]))
  if (existsSync(entry + '.json') && existsSync(entry + '.o')) {
    const record: { key: string; inputs: Record<string, string> } = JSON.parse(
      read(entry + '.json'),
    )
    if (
      record.key === key &&
      Object.entries(record.inputs).every(([path, digest]) => inputSha(path) === digest)
    ) {
      copyFileSync(entry + '.o', output)
      return
    }
  }
  mkdirSync(cache, { recursive: true })
  const depfile = entry + '.d'
  return {
    command: [...args, '-MD', '-MF', depfile],
    record() {
      const inputs = depfilePaths(depfile, cwd)
      copyFileSync(output, entry + '.o')
      writeJson(entry + '.json', {
        key,
        inputs: Object.fromEntries(inputs.map((path) => [path, inputSha(path)])),
      })
    },
  }
}
export function depfilePaths(depfile: string, cwd: string): string[] {
  return read(depfile)
    .replaceAll('\\\r\n', ' ')
    .replaceAll('\\\n', ' ')
    .split(/(?<!\\)\s+/)
    .slice(1)
    .filter(Boolean)
    .map((path) => resolve(cwd, path.replaceAll('\\ ', ' ')))
}
export function compileOnce(args: string[], cwd: string, cache: string) {
  const step = prepareCompile(args, cwd, cache)
  if (!step) return
  run(step.command, cwd)
  step.record()
}
// parallel translation units share inputs. generated headers can change between batches.
export function compileBatch(out: string, cache: string) {
  const digests = new Map<string, string>()
  const inputSha = (path: string) => {
    const known = digests.get(path)
    if (known) return known
    const digest = contentSha(path)
    if (digest) digests.set(path, digest)
    return digest
  }
  return async (args: string[], cwd = out) => {
    const step = prepareCompile(args, cwd, cache, inputSha)
    if (!step) return
    await runAsync(step.command, cwd)
    step.record()
  }
}
export function files(root: string): string[] {
  return readdirSync(root, { withFileTypes: true })
    .flatMap((entry) =>
      entry.isDirectory() ? files(join(root, entry.name)) : [join(root, entry.name)],
    )
    .sort()
}
// the archives, objects and scripts a recorded link reads, by their position in its argv.
export function linkInputs(argv: readonly string[], cwd: string): [number, string][] {
  return argv.flatMap((arg, index): [number, string][] =>
    index > 0 &&
    argv[index - 1] !== '-o' &&
    /\.(a|o|js)$/.test(arg) &&
    !arg.startsWith('-')
      ? [[index, resolve(cwd, arg)]]
      : [],
  )
}
// ninja emits POSIX shell quoting, including quoted exported-function JSON.
export function shellSplit(source: string): string[] {
  const result: string[] = []
  let word = '',
    quote = '',
    active = false
  for (let i = 0; i < source.length; i++) {
    const ch = source[i]
    if (ch === '\\' && quote !== "'") {
      word += source[++i]
      active = true
    } else if (quote) {
      if (ch === quote) quote = ''
      else word += ch
    } else if (ch === '"' || ch === "'") {
      quote = ch
      active = true
    } else if (/\s/.test(ch)) {
      if (active) result.push(word)
      word = ''
      active = false
    } else {
      word += ch
      active = true
    }
  }
  if (quote) throw Error('unterminated ninja shell quote')
  if (active) result.push(word)
  return result
}
export function leb(value: number): Buffer {
  const result: number[] = []
  do {
    const byte = value & 127
    value = Math.floor(value / 128)
    result.push(byte | (value ? 128 : 0))
  } while (value)
  return Buffer.from(result)
}
export function reader(data: Uint8Array) {
  return {
    uint(pos: number): [number, number] {
      let value = 0,
        shift = 0
      for (;;) {
        const byte = data[pos++]
        if (byte === undefined || shift > 35) throw Error('invalid wasm LEB')
        value += (byte & 127) * 2 ** shift
        if (byte < 128) return [value, pos]
        shift += 7
      }
    },
    string(pos: number): [string, number] {
      const [length, start] = this.uint(pos)
      return [Buffer.from(data.slice(start, start + length)).toString(), start + length]
    },
  }
}
export function nativeExports(root: string, backend?: 'graphite' | 'headless'): string[] {
  const main = new Set([
    'engine',
    ...(backend === undefined || backend === 'graphite' ? ['webgpu'] : []),
    'controller',
    'layout',
    'yoga_algorithm',
    'binding',
    'text',
  ])
  const linked = new Set<string>(),
    families = new Set<string>()
  for (const [, group, contents] of read(join(root, 'sources.gni')).matchAll(
    /^peach_(\w+)_sources = \[([\s\S]*?)\]/gm,
  )) {
    const target = main.has(group) ? linked : families
    for (const [, source] of contents.matchAll(
      /"\/\/modules\/canvaskit\/peach\/([^"\n]+)"/g,
    ))
      target.add(join(root, source))
  }
  return [
    ...new Set(
      files(root)
        .filter(
          (p) =>
            /\.(cpp|inc)$/.test(p) &&
            !p.endsWith('abi_side.cpp') &&
            (!families.has(p) || linked.has(p)),
        )
        .flatMap((p) => {
          const source = read(p).replace(/\/\*[\s\S]*?\*\/|\/\/[^\n]*/g, '')
          return [
            ...source.matchAll(
              /EMSCRIPTEN_KEEPALIVE\s+[^;{}]*?\b(\w+)\s*\([^;{}]*?\)\s*\{/g,
            ),
          ]
            .map((match) => '_' + match[1])
            .filter(
              (name) =>
                backend === undefined ||
                backend === 'headless' ||
                !name.startsWith('_peach_headless_'),
            )
        }),
    ),
  ].sort()
}
export function inspect(path: string) {
  const module = new WebAssembly.Module(bytes(path))
  return {
    imports: WebAssembly.Module.imports(module).map(({ module, name, kind }) => ({
      module,
      name,
      kind,
    })),
    exports: WebAssembly.Module.exports(module),
  }
}
export type Signature = [string, string[]] | [string, boolean]
export function signatures(path: string): Record<string, Signature> {
  const data = bytes(path),
    r = reader(data),
    types: [string, string[]][] = [],
    result: Record<string, Signature> = {}
  const primitives: Record<number, string> = {
    127: 'uint32_t',
    126: 'uint64_t',
    125: 'float',
    124: 'double',
  }
  let pos = 8
  while (pos < data.length) {
    const kind = data[pos]
    let [length, cursor] = r.uint(pos + 1)
    const end = cursor + length
    if (kind === 1) {
      let count
      ;[count, cursor] = r.uint(cursor)
      for (let i = 0; i < count; i++) {
        if (data[cursor++] !== 96) throw Error('unexpected wasm type')
        let n
        ;[n, cursor] = r.uint(cursor)
        const params = [...data.subarray(cursor, cursor + n)].map((b) => primitives[b])
        cursor += n
        ;[n, cursor] = r.uint(cursor)
        if (n > 1) throw Error('multi-value import')
        const returns = n ? primitives[data[cursor]] : 'void'
        cursor += n
        types.push([returns, params])
      }
    } else if (kind === 2) {
      let count
      ;[count, cursor] = r.uint(cursor)
      for (let i = 0; i < count; i++) {
        let module, name
        ;[module, cursor] = r.string(cursor)
        ;[name, cursor] = r.string(cursor)
        const k = data[cursor++]
        if (k === 0) {
          let index
          ;[index, cursor] = r.uint(cursor)
          result[name] = types[index]
        } else if (k === 1 || k === 2) {
          if (k === 1) cursor++
          let flags
          ;[flags, cursor] = r.uint(cursor)
          ;[, cursor] = r.uint(cursor)
          if (flags & 1) [, cursor] = r.uint(cursor)
        } else if (k === 3) {
          result['@' + module + '.' + name] = [
            primitives[data[cursor]],
            Boolean(data[cursor + 1]),
          ]
          cursor += 2
        } else throw Error('unsupported wasm import kind ' + k)
      }
    }
    pos = end
  }
  return result
}
