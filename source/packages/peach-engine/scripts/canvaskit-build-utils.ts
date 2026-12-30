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
import { dirname, join, resolve, sep } from 'node:path'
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
export function runAsync(
  args: string[],
  cwd?: string,
  env?: NodeJS.ProcessEnv,
): Promise<void> {
  return new Promise((done, fail) => {
    const child = spawn(args[0], args.slice(1), {
      cwd,
      ...(env ? { env } : {}),
      stdio: 'inherit',
    })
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
function fileStamp(path: string, before?: bigint): string | null {
  try {
    const st = statSync(path, { bigint: true })
    if (!st.isFile() || (before !== undefined && st.ctimeNs > before)) return null
    return `${st.mtimeNs}:${st.ctimeNs}:${st.size}:${st.ino}:${st.dev}`
  } catch {
    return null
  }
}
const contentShas = new Map<string, { stamp: string; sha: string }>()
export function contentSha(path: string): string | null {
  return digestAt(path, fileStamp(path))
}
function digestAt(path: string, stamp: string | null) {
  if (!stamp) return null
  const known = contentShas.get(path)
  if (known?.stamp === stamp) return known.sha
  const digest = sha(bytes(path))
  contentShas.set(path, { stamp, sha: digest })
  return digest
}
function requiredDigest(path: string): string {
  const digest = contentSha(path)
  if (!digest) throw new Error(`missing CanvasKit build input: ${path}`)
  return digest
}

// a relink after an SDK or flag change also needs fresh translation units.
function compilerInputs(emcc: string) {
  return [
    requiredDigest(emcc),
    requiredDigest(join(dirname(emcc), 'emscripten-version.txt')),
    process.env.EMCC_CFLAGS ?? '',
  ]
}

export function recipeSha(emcc: string, scopeFiles: readonly string[]): string {
  const scripts = dirname(fileURLToPath(import.meta.url))
  const recipes = [...new Set(scopeFiles)]
    .sort()
    .map((name) => [name, requiredDigest(join(scripts, name))])
  return sha(JSON.stringify([recipes, compilerInputs(emcc)]))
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
  const limits = [
    process.env.JOBS,
    process.env.CONTRAST_HEAVY_CPU_CORES,
    process.env.TM_EXEC_CPU_CORES,
  ]
    .map(Number)
    .filter((n) => Number.isInteger(n) && n > 0)
  return limits.length ? Math.min(...limits) : 4
}
// the variant lock must outlive every compiler writing into its tree.
export async function finishTogether<const T extends readonly unknown[]>(tasks: T) {
  try {
    return await Promise.all(tasks)
  } catch (error) {
    await Promise.allSettled(tasks)
    throw error
  }
}
export async function parallelLimit<T>(
  limit: number,
  items: readonly T[],
  fn: (item: T) => Promise<void>,
): Promise<void> {
  const workers = Math.max(1, Math.min(limit, items.length))
  let next = 0
  await finishTogether(
    Array.from({ length: workers }, async () => {
      try {
        while (next < items.length) await fn(items[next++]!)
      } catch (error) {
        next = items.length
        throw error
      }
    }),
  )
}
function readCompileRecord(path: string) {
  try {
    const record: { key: string; inputs: Record<string, string>; outputSha?: string } =
      JSON.parse(read(path))
    if (
      record?.inputs &&
      typeof record.inputs === 'object' &&
      !Array.isArray(record.inputs)
    )
      return record
  } catch {
    return
  }
}

export const isNativeHeader = (file: string) => /\.(?:h|hh|hpp|inc|inl)$/.test(file)

// quoted includes search beside the client before the shims and the pinned headers.
export function usdHeaders(engine = resolve(import.meta.dirname, '..')) {
  const client = join(engine, 'native/peach/usd')
  const root = join(client, 'shims')
  const flag = '-I' + root
  let names: string | undefined
  return {
    root,
    flag,
    inputs(args: string[]) {
      if (!args.includes(flag)) return args
      names ??= JSON.stringify(
        existsSync(client)
          ? readdirSync(client, { recursive: true, encoding: 'utf8' })
              .filter((file) => file.startsWith('shims' + sep) || isNativeHeader(file))
              .sort()
          : [],
      )
      return [...args, names]
    },
  }
}

function prepareCompile(
  args: string[],
  cwd: string,
  cache: string,
  digests?: Map<string, string>,
  headers = usdHeaders(),
) {
  const inputSha = (path: string, before?: bigint) => {
    const known = digests?.get(path)
    if (known && before === undefined) return known
    const digest = digestAt(path, fileStamp(path, before))
    if (known && known !== digest) throw new Error(`compile input changed: ${path}`)
    if (digest) digests?.set(path, digest)
    return digest
  }
  const output = resolve(cwd, args[args.indexOf('-o') + 1])
  const entry = join(cache, sha(output))
  const key = sha(
    JSON.stringify([cwd, headers.inputs(args), compilerInputs(resolve(cwd, args[0]!))]),
  )
  const object = entry + '.o'
  const metadata = entry + '.json'
  const record = existsSync(metadata) && readCompileRecord(metadata)
  if (
    record &&
    record.key === key &&
    Object.keys(record.inputs).length > 0 &&
    Object.entries(record.inputs).every(
      ([path, digest]) => digest && inputSha(path) === digest,
    )
  ) {
    // older objects without a digest must predate the commit of their depfile record.
    const expected =
      record.outputSha ??
      (existsSync(object) &&
        statSync(object, { bigint: true }).ctimeNs <
          statSync(metadata, { bigint: true }).ctimeNs &&
        contentSha(object))
    if (expected && contentSha(output) === expected) return
    if (expected && contentSha(object) === expected) {
      copyFileSync(object, output)
      return
    }
  }
  mkdirSync(cache, { recursive: true })
  const depfile = entry + '.d'
  // clang reports headers after compiling. use the same clock as their ctimes.
  writeFileSync(depfile, '')
  const started = statSync(depfile, { bigint: true }).ctimeNs
  return {
    command: [...args, '-MD', '-MF', depfile],
    record() {
      const inputs = Object.fromEntries(
        depfilePaths(depfile, cwd).map((path) => {
          const digest = inputSha(path, started)
          if (!digest) throw new Error(`compile input changed: ${path}`)
          return [path, digest]
        }),
      )
      const outputSha = sha(bytes(output))
      copyFileSync(output, object)
      writeJson(metadata, { key, outputSha, inputs })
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
    .map((path) => resolve(cwd, path.replace(/\\([ #])/g, '$1').replaceAll('$$', '$')))
}
export function compileOnce(args: string[], cwd: string, cache: string) {
  const step = prepareCompile(args, cwd, cache)
  if (!step) return
  run(step.command, cwd)
  step.record()
}
export function createJobLimiter(limit: number) {
  let available = Math.max(1, limit)
  const waiters: { cores: number; wake: () => void }[] = []
  let failure: { error: unknown } | undefined
  return async <T>(fn: () => Promise<T>, cores = 1): Promise<T> => {
    if (!Number.isInteger(cores) || cores < 1 || cores > Math.max(1, limit))
      throw new Error(`invalid CanvasKit core request: ${cores} of ${limit}`)
    // a link takes its entire share together, ahead of later compiles.
    if (!waiters.length && available >= cores) available -= cores
    else await new Promise<void>((wake) => waiters.push({ cores, wake }))
    try {
      if (failure) throw failure.error
      return await fn()
    } catch (error) {
      failure ??= { error }
      throw error
    } finally {
      available += cores
      while (waiters.length && waiters[0]!.cores <= available) {
        const next = waiters.shift()!
        available -= next.cores
        next.wake()
      }
    }
  }
}
// parallel translation units share inputs. generated headers can change between batches.
export type BatchFactory = (
  inputs?: Map<string, string>,
) => ReturnType<typeof compileBatch>
export function compileBatch(
  out: string,
  cache: string,
  digests = new Map<string, string>(),
  limitJob?: <T>(fn: () => Promise<T>) => Promise<T>,
) {
  const headers = usdHeaders()
  return async (args: string[], cwd = out) => {
    const step = prepareCompile(args, cwd, cache, digests, headers)
    if (!step) return
    const exec = async () => {
      await runAsync(step.command, cwd)
      step.record()
    }
    await (limitJob ? limitJob(exec) : exec())
  }
}

function isStringTriple(value: unknown): value is [string, string, string] {
  return (
    Array.isArray(value) &&
    value.length === 3 &&
    typeof value[0] === 'string' &&
    typeof value[1] === 'string' &&
    typeof value[2] === 'string'
  )
}

function verifyStampedEntries(entries: [string, string, string][]): {
  ok: boolean
  refreshed: boolean
} {
  let refreshed = false
  for (const entry of entries) {
    const [filePath, savedStamp, savedSha] = entry
    const stamp = fileStamp(filePath)
    if (!stamp) return { ok: false, refreshed: false }
    if (stamp !== savedStamp) {
      if (digestAt(filePath, stamp) !== savedSha) return { ok: false, refreshed: false }
      entry[1] = stamp
      refreshed = true
    }
  }
  return { ok: true, refreshed }
}

// caches a whole side module's deduplicated depfile inputs so warm builds stat ~2k
// unique headers instead of reparsing hundreds of MB of per-unit step-cache JSONs.
export function readCompileGroup<T>(
  cachePath: string,
  expectedKey: string,
  expectedOutputs: readonly string[],
  validateExtra: (value: unknown) => value is T,
): { extra: T; inputs: Map<string, string> } | null {
  if (!existsSync(cachePath)) return null
  let parsed: unknown
  try {
    parsed = JSON.parse(read(cachePath))
  } catch {
    return null
  }
  if (!parsed || typeof parsed !== 'object' || Array.isArray(parsed)) return null
  if (Reflect.get(parsed, 'version') !== 1) return null
  if (Reflect.get(parsed, 'key') !== expectedKey) return null
  const rawInputs: unknown = Reflect.get(parsed, 'inputs')
  const rawOutputs: unknown = Reflect.get(parsed, 'outputs')
  const rawExtra: unknown = Reflect.get(parsed, 'extra')
  if (
    !Array.isArray(rawInputs) ||
    rawInputs.length === 0 ||
    !Array.isArray(rawOutputs) ||
    rawOutputs.length !== expectedOutputs.length ||
    !rawInputs.every(isStringTriple) ||
    !rawOutputs.every(isStringTriple) ||
    !validateExtra(rawExtra)
  ) {
    return null
  }
  const outputPaths = new Set(rawOutputs.map(([p]) => p))
  if (expectedOutputs.some((p) => !outputPaths.has(p))) return null
  const inCheck = verifyStampedEntries(rawInputs)
  if (!inCheck.ok) return null
  const outCheck = verifyStampedEntries(rawOutputs)
  if (!outCheck.ok) return null
  if (inCheck.refreshed || outCheck.refreshed) {
    writeJson(cachePath, {
      version: 1,
      key: expectedKey,
      inputs: rawInputs,
      outputs: rawOutputs,
      extra: rawExtra,
    })
  }
  return {
    extra: rawExtra,
    inputs: new Map(rawInputs.map(([p, , digest]) => [p, digest])),
  }
}

export function writeCompileGroup<T>(
  cachePath: string,
  key: string,
  digests: ReadonlyMap<string, string>,
  outputPaths: readonly string[],
  extra: T,
): void {
  const inputs: [string, string, string][] = []
  for (const [filePath, digest] of digests) {
    const stamp = fileStamp(filePath)
    if (!stamp || digestAt(filePath, stamp) !== digest)
      throw new Error(`side module input changed: ${filePath}`)
    inputs.push([filePath, stamp, digest])
  }
  const outputs: [string, string, string][] = []
  for (const outPath of outputPaths) {
    const stamp = fileStamp(outPath)
    const digest = digestAt(outPath, stamp)
    if (!stamp || !digest) return
    outputs.push([outPath, stamp, digest])
  }
  if (inputs.length === 0 || outputs.length === 0) return
  writeJson(cachePath, { version: 1, key, inputs, outputs, extra })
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
