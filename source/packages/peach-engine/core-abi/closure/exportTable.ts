import { spawnSync } from 'node:child_process'
import { readdirSync, readFileSync, statSync } from 'node:fs'
import { join } from 'node:path'

// a parameter or result as the native calling convention sees it; a pointer
// travels as its address, as a wasm pointer travels as its offset
type Scalar =
  | 'void'
  | 'pointer'
  | 'double'
  | 'float'
  | 'bool'
  | 'int8_t'
  | 'uint8_t'
  | 'int16_t'
  | 'uint16_t'
  | 'int32_t'
  | 'uint32_t'
  | 'int64_t'
  | 'uint64_t'
  | 'intptr_t'
  | 'uintptr_t'

const builtins = new Map<string, Scalar>([
  ['void', 'void'],
  ['double', 'double'],
  ['float', 'float'],
  ['bool', 'bool'],
  ['char', 'int8_t'],
  ['signed char', 'int8_t'],
  ['int8_t', 'int8_t'],
  ['unsigned char', 'uint8_t'],
  ['uint8_t', 'uint8_t'],
  ['short', 'int16_t'],
  ['int16_t', 'int16_t'],
  ['unsigned short', 'uint16_t'],
  ['uint16_t', 'uint16_t'],
  ['char16_t', 'uint16_t'],
  ['int', 'int32_t'],
  ['signed', 'int32_t'],
  ['signed int', 'int32_t'],
  ['int32_t', 'int32_t'],
  ['unsigned', 'uint32_t'],
  ['unsigned int', 'uint32_t'],
  ['uint32_t', 'uint32_t'],
  ['char32_t', 'uint32_t'],
  // wasm32 passes these as i32 numbers, so the native host does too
  ['long', 'intptr_t'],
  ['intptr_t', 'intptr_t'],
  ['ptrdiff_t', 'intptr_t'],
  ['unsigned long', 'uintptr_t'],
  ['size_t', 'uintptr_t'],
  ['uintptr_t', 'uintptr_t'],
  // i64 on wasm too, which JavaScript sees as a BigInt
  ['long long', 'int64_t'],
  ['int64_t', 'int64_t'],
  ['unsigned long long', 'uint64_t'],
  ['uint64_t', 'uint64_t'],
])

export interface EngineExport {
  name: string
  result: Scalar
  params: Scalar[]
}

function sourceFiles(root: string, skip: (path: string) => boolean): string[] {
  return readdirSync(root).flatMap((name) => {
    const path = join(root, name)
    if (skip(path)) return []
    if (statSync(path).isDirectory()) return sourceFiles(path, skip)
    return /\.(cpp|cc|h|hpp|inc)$/.test(name) ? [path] : []
  })
}

function withoutComments(text: string): string {
  return text.replace(/\/\*[\s\S]*?\*\//g, ' ').replace(/\/\/[^\n]*/g, '')
}

// typedef and enum names resolve to the scalar they pass as
function aliases(texts: string[]): Map<string, Scalar> {
  const found = new Map<string, Scalar>()
  const scalar = (type: string) => builtins.get(type.replace(/\s+/g, ' ').trim())
  for (const text of texts) {
    for (const [, type, name] of text.matchAll(/typedef\s+([\w\s]+?)\s+(\w+)\s*;/g)) {
      const resolved = scalar(type.replace(/\b(const|struct)\b/g, ''))
      if (resolved && resolved !== 'void') found.set(name, resolved)
    }
    for (const [, name, type] of text.matchAll(/using\s+(\w+)\s*=\s*([\w\s]+?)\s*;/g)) {
      const resolved = scalar(type)
      if (resolved && resolved !== 'void') found.set(name, resolved)
    }
    for (const [, name, type] of text.matchAll(
      /enum\s+(?:class\s+|struct\s+)?(\w+)\s*(?::\s*([\w\s]+?))?\s*\{/g,
    ))
      found.set(name, (type && scalar(type)) || 'int32_t')
    for (const [, name] of text.matchAll(/typedef\s+enum\s*\w*\s*\{[^}]*\}\s*(\w+)\s*;/g))
      found.set(name, 'int32_t')
  }
  return found
}

function scalarOf(declared: string, named: Map<string, Scalar>): Scalar | undefined {
  const type = declared
    .replace(/"C"|\b(?:const|volatile|struct|enum|inline|static|extern)\b/g, ' ')
    .replace(/\s+/g, ' ')
    .trim()
  if (/[*[]/.test(type)) return 'pointer'
  if (type.includes('&')) return undefined
  return builtins.get(type) ?? named.get(type.slice(type.lastIndexOf(':') + 1))
}

function parameterType(parameter: string): string {
  const text = parameter.replace(/=.*$/, '').trim()
  if (/\[\s*\w*\s*\]$/.test(text)) return text.replace(/\w*\s*\[\s*\w*\s*\]$/, '*')
  const star = Math.max(text.lastIndexOf('*'), text.lastIndexOf('&'))
  if (star >= 0) return text.slice(0, star + 1)
  const words = text.split(/\s+/)
  return words.length > 1 &&
    !builtins.has(words.at(-1)!) &&
    !/^(int|long|short|char)$/.test(words.at(-1)!)
    ? words.slice(0, -1).join(' ')
    : text
}

function symbolsOf(objects: string[], filter: string, prefix: string): Set<string> {
  const listed = spawnSync('nm', ['-g', filter, ...objects], {
    encoding: 'utf8',
    maxBuffer: 1 << 28,
  })
  if (listed.status !== 0) throw new Error('nm failed: ' + listed.stderr)
  const symbols = new Set<string>()
  for (const line of listed.stdout.split('\n')) {
    const symbol = line.trim().split(/\s+/).at(-1) ?? ''
    if (symbol && !symbol.endsWith(':')) symbols.add(symbol.slice(prefix.length))
  }
  return symbols
}

// every C function named peach_ the given objects define, and the engine
// symbols they reach that only files pending conversion define. a wasm build
// exports some by an EMSCRIPTEN_KEEPALIVE mark and the rest by a name list.
// prefix is the target's C symbol prefix ('_' on Apple platforms)
export function engineExports(roots: string[], objects: string[], prefix: string) {
  const texts = roots
    .flatMap((root) => sourceFiles(root, (path) => /\/(third_party|tmp)$/.test(path)))
    .map((path) => withoutComments(readFileSync(path, 'utf8')))
  const named = aliases(texts)
  const defined = symbolsOf(objects, '--defined-only', prefix)
  const pending = [...symbolsOf(objects, '--undefined-only', prefix)]
    .filter((symbol) => !defined.has(symbol) && /^(?:peach|_ZN?K?\d+peach)/.test(symbol))
    .sort()
  const found = new Map<string, EngineExport>()
  const unsupported = new Set<string>()
  const declaration = String.raw`((?:extern\s+"C"\s+)?[\w:\s*]+?)\s*\b(\w+)\s*\(([^()]*)\)\s*(?:noexcept\s*)?[{;]`
  const collect = (pattern: RegExp, marked: boolean) => {
    const pass = new Map<string, EngineExport>()
    for (const text of texts)
      for (const [, result, name, params] of text.matchAll(pattern)) {
        if (!defined.has(name) || found.has(name)) continue
        const resolved = scalarOf(result, named)
        // an unmarked match with no result type is a call statement
        if (!resolved && !marked) continue
        const list =
          params.trim() === '' || params.trim() === 'void' ? [] : params.split(',')
        const types = list.map((param) => scalarOf(parameterType(param), named))
        if (!resolved || types.some((type) => !type || type === 'void')) {
          unsupported.add(name)
          continue
        }
        const entry = {
          name,
          result: resolved,
          params: types.filter((type) => type !== undefined),
        }
        const previous = pass.get(name)
        if (previous && JSON.stringify(previous) !== JSON.stringify(entry))
          throw new Error(`export ${name} is declared with two signatures`)
        pass.set(name, entry)
      }
    for (const [name, entry] of pass) found.set(name, entry)
  }
  collect(new RegExp(String.raw`EMSCRIPTEN_KEEPALIVE\s+` + declaration, 'g'), true)
  // where a marked export and a core function share a name, the mark wins
  collect(
    new RegExp(
      String.raw`(?:^[ \t]*|[;{}]\s*)(?=[\w:\s*"]*\bpeach_)` + declaration,
      'gm',
    ),
    false,
  )
  for (const name of found.keys()) unsupported.delete(name)
  return {
    exports: [...found.values()].sort((a, b) => a.name.localeCompare(b.name)),
    pending,
    unsupported: [...unsupported].sort(),
  }
}

// the desktop engine links only the files it compiles, so an optional peach_
// function needs a default in one of them
export function undefinedWeakSymbols(files: string[]): string[] {
  const texts = files.map((file) => withoutComments(readFileSync(file, 'utf8')))
  const weak = new Set<string>()
  const defined = new Set<string>()
  for (const text of texts) {
    for (const [, name] of text.matchAll(
      /__attribute__\(\(weak\)\)[^;{}()]*?\b(peach_\w+)\s*\([^(){}]*\)\s*(?:noexcept\s*)?;/g,
    ))
      weak.add(name)
    for (const [, name] of text.matchAll(
      /\b(peach_\w+)\s*\([^(){};]*\)\s*(?:noexcept\s*)?\{/g,
    ))
      defined.add(name)
  }
  return [...weak].filter((name) => !defined.has(name)).sort()
}

const cType = (type: Scalar) => (type === 'pointer' ? 'void*' : type)

// wasm hands a JavaScript number to an i32 parameter through ToInt32 and
// returns an i32 as a signed number; the thunks keep both conversions. a 64
// bit integer is a BigInt on both sides, its bits carried in the double's slot
const wide = (type: Scalar) => type === 'int64_t' || type === 'uint64_t'
function argument(type: Scalar, index: number) {
  const value = `a[${index}]`
  if (type === 'pointer')
    return `reinterpret_cast<void*>(static_cast<uintptr_t>(${value}))`
  if (type === 'double') return value
  if (type === 'float') return `static_cast<float>(${value})`
  if (type === 'bool') return `int32(${value}) != 0`
  if (wide(type)) return `static_cast<${type}>(std::bit_cast<uint64_t>(${value}))`
  if (type === 'intptr_t' || type === 'uintptr_t')
    return `static_cast<${type}>(static_cast<int64_t>(${value}))`
  return `static_cast<${type}>(int32(${value}))`
}

function result(type: Scalar, call: string) {
  if (type === 'void') return `${call}; return 0;`
  if (type === 'pointer')
    return `return static_cast<double>(reinterpret_cast<uintptr_t>(${call}));`
  if (wide(type)) return `return std::bit_cast<double>(static_cast<uint64_t>(${call}));`
  if (
    type === 'double' ||
    type === 'float' ||
    type === 'intptr_t' ||
    type === 'uintptr_t'
  )
    return `return static_cast<double>(${call});`
  return `return static_cast<int32_t>(${call});`
}

// exports.h PEACH_RESULT_* and the mask of BigInt parameters
function resultKind(type: Scalar) {
  if (type === 'void') return 'PEACH_RESULT_VOID'
  if (type === 'int64_t') return 'PEACH_RESULT_INT64'
  if (type === 'uint64_t') return 'PEACH_RESULT_UINT64'
  return 'PEACH_RESULT_NUMBER'
}
function bigints(params: Scalar[]) {
  const mask = params.reduce(
    (bits, type, index) => (wide(type) ? bits | (1n << BigInt(index)) : bits),
    0n,
  )
  return `0x${mask.toString(16)}ull`
}

export function exportTableSource(
  exports: EngineExport[],
  pending: string[],
  prefix: string,
): string {
  const wide = exports.find((entry) => entry.params.length > 64)
  if (wide)
    throw new Error(`${wide.name} takes more than PEACH_EXPORT_MAX_ARITY arguments`)
  const lines = [
    '#include <bit>',
    '#include <cmath>',
    '#include <cstdint>',
    '#include <cstdio>',
    '#include <cstdlib>',
    '#include "exports.h"',
    'static int32_t int32(double value) {',
    '  if (!std::isfinite(value)) return 0;',
    '  return static_cast<int32_t>(static_cast<uint32_t>(static_cast<int64_t>(std::fmod(std::trunc(value), 4294967296.0))));',
    '}',
    // a definition from the host or a converted file replaces each of these
    '[[noreturn]] static void pending(const char* symbol) {',
    '  std::fprintf(stderr, "engine symbol pending conversion: %s\\n", symbol);',
    '  std::abort();',
    '}',
    ...pending.map(
      (symbol, index) =>
        `extern "C" [[noreturn]] __attribute__((weak)) void pending_${index}() __asm__("${prefix}${symbol}");\nvoid pending_${index}() { pending("${symbol}"); }`,
    ),
    'extern "C" {',
    ...exports.map(
      ({ name, result, params }) =>
        `${cType(result)} ${name}(${params.map(cType).join(', ')});`,
    ),
    '}',
    ...exports.map(
      ({ name, result: type, params }) =>
        `static double call_${name}(const double* a) { ${result(type, `${name}(${params.map(argument).join(', ')})`)} }`,
    ),
    // a wasm module also exports its allocator, which TypeScript fills buffers through
    'static double call_malloc(const double* a) { return static_cast<double>(reinterpret_cast<uintptr_t>(std::malloc(static_cast<size_t>(a[0])))); }',
    'static double call_free(const double* a) { std::free(reinterpret_cast<void*>(static_cast<uintptr_t>(a[0]))); return 0; }',
    'extern "C" const peach_export peach_exports[] = {',
    '  {"_malloc", call_malloc, 1, PEACH_RESULT_NUMBER, 0},',
    '  {"_free", call_free, 1, PEACH_RESULT_VOID, 0},',
    ...exports.map(
      ({ name, result, params }) =>
        `  {"_${name}", call_${name}, ${params.length}, ${resultKind(result)}, ${bigints(params)}},`,
    ),
    '};',
    `extern "C" const int peach_export_count = ${exports.length + 2};`,
    '',
  ]
  return lines.join('\n')
}
