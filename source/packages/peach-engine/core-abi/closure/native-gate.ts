// keeps engine c++ free of javascript values (plans/peach/native-link.md).
//   bun native-gate.ts                                    scan native/ for files naming a javascript value
//   bun native-gate.ts check <file...> --core <dir>      also compile each native-relative file natively and to wasm
//   bun native-gate.ts host-imports <obj-or-archive...>  fail if any compiled PEACH_HOST_IMPORT has no native answer
import { execFileSync, spawnSync } from 'node:child_process'
import { existsSync, mkdtempSync, readdirSync, readFileSync, statSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, relative, resolve } from 'node:path'

const here = import.meta.dirname
const native = resolve(here, '../../native')
const hostImportPrefix = 'peach_host_import__'
const generatedExportsObject = /(?:^|[:/(])exports\.o\)?$/

export interface HostImportGateResult {
  required: string[]
  defined: string[]
  missing: string[]
  pendingStubs: string[]
  jsInvokeCallers: string[]
  jsEnginePresent: boolean
}

function stripSymbolPrefix(symbol: string): string {
  return symbol.startsWith('_') ? symbol.slice(1) : symbol
}

// Inspects compiled objects, static archives, or a linked binary using `nm`:
// fails when any reachable `peach_host_import__<name>` has no matching strong
// native definition, when weak/pending abort stubs (exports.o) remain, or when
// a zero-JS build still links JS `peach_host_invoke` / `peachInstallEngine`.
export function checkHostImports(
  inputs: string[],
  options: { allowJsInvoke?: boolean; excludeObjects?: Set<string> } = {},
): HostImportGateResult {
  const required = new Set<string>()
  const defined = new Set<string>()
  const pendingStubs = new Set<string>()
  const jsInvokeCallers = new Set<string>()
  let jsEnginePresent = false

  const macho = process.platform === 'darwin'
  const flags = macho ? ['-gm', '-A'] : ['-g']
  const nm = spawnSync('nm', [...flags, ...inputs], {
    encoding: 'utf8',
    maxBuffer: 1 << 28,
    windowsHide: true,
  })
  if (nm.status !== 0) {
    throw new Error(`nm failed inspecting host imports: ${nm.stderr || nm.stdout}`)
  }

  let currentObject = inputs.length === 1 ? inputs[0]! : ''
  for (const raw of nm.stdout.split('\n')) {
    let line = raw.trim()
    if (!line) continue
    if (line.endsWith(':')) {
      currentObject = line.slice(0, -1)
      continue
    }
    const prefix = macho ? /^(.+?):\s+/.exec(line) : null
    if (prefix) {
      currentObject = prefix[1]!
      line = line.slice(prefix[0].length)
    }
    if (options.excludeObjects?.has(currentObject)) continue
    let isUndefined = false
    let isWeak = false
    let sym = ''
    if (macho) {
      isUndefined = line.includes('(undefined)')
      isWeak = !isUndefined && /\bweak\b/.test(line)
      const cleaned = line.replace(/\s+\(from [^)]+\)$/, '')
      sym = stripSymbolPrefix(cleaned.split(/\s+/).at(-1) ?? '')
    } else {
      const parts = line.split(/\s+/)
      // nm output: either "<addr> <type> <sym>" (3 cols) or "U <sym>" (2 cols)
      const type = parts.length >= 3 ? parts[1]! : parts[0]!
      isUndefined = type === 'U'
      isWeak = type === 'W' || type === 'w' || type === 'V' || type === 'v'
      sym = stripSymbolPrefix(parts.at(-1) ?? '')
    }
    if (!sym) continue

    if (sym === 'peachInstallEngine' && !isUndefined) {
      jsEnginePresent = true
    }
    if (sym === 'peach_host_invoke' && isUndefined) {
      // ignore host_import_table.o and the generated export table thunk in exports.o;
      // flag any engine object still using string JS dispatch
      if (
        !currentObject.includes('host_import_table') &&
        !generatedExportsObject.test(currentObject)
      )
        jsInvokeCallers.add(currentObject)
    }
    if (sym.startsWith(hostImportPrefix)) {
      const importName = sym.slice(hostImportPrefix.length)
      if (isUndefined) {
        required.add(importName)
      } else if (isWeak || generatedExportsObject.test(currentObject)) {
        pendingStubs.add(importName)
      } else {
        defined.add(importName)
      }
    }
  }

  const missing = [...required].filter((name) => !defined.has(name)).sort()
  return {
    required: [...required].sort(),
    defined: [...defined].sort(),
    missing,
    pendingStubs: [...pendingStubs].sort(),
    jsInvokeCallers: options.allowJsInvoke ? [] : [...jsInvokeCallers].sort(),
    jsEnginePresent: options.allowJsInvoke ? false : jsEnginePresent,
  }
}

export function formatHostImportGateFailure(result: HostImportGateResult): string | null {
  const problems: string[] = []
  if (result.missing.length) {
    problems.push(
      `${result.missing.length} host import(s) have no native answer:\n  ` +
        result.missing.join('\n  '),
    )
  }
  if (result.pendingStubs.length) {
    problems.push(
      `${result.pendingStubs.length} pending abort stub(s) remain:\n  ` +
        result.pendingStubs.join('\n  '),
    )
  }
  if (result.jsEnginePresent) {
    problems.push('linked binary still contains PeachMacEngine (peachInstallEngine)')
  }
  if (result.jsInvokeCallers.length) {
    problems.push(
      `${result.jsInvokeCallers.length} object(s) still reference peach_host_invoke:\n  ` +
        result.jsInvokeCallers.join('\n  '),
    )
  }
  return problems.length ? `host-import gate failed:\n${problems.join('\n')}` : null
}
const javascript =
  /\bemscripten::|\bval::|\bconst val\b|\bval [A-Za-z_]+[(;=,)]|^\s*EM_JS\(|\bEM_ASM|EMSCRIPTEN_BINDINGS|emscripten\/(bind|val)\.h/
const hostImportArguments =
  /PEACH_(?:LEGACY_)?HOST_IMPORT\(\s*[^,]+,\s*(\w+),\s*\([^)]*\),\s*\([^)]*\b(?:arguments|break|case|catch|class|const|continue|debugger|default|delete|do|else|enum|eval|export|extends|false|finally|for|function|if|import|in|instanceof|let|new|null|return|static|super|switch|this|throw|true|try|typeof|var|void|while|with|yield)\b[^)]*\)/g

// javascript may appear only in a branch that compiles for wasm alone: `#ifdef __EMSCRIPTEN__`,
// `#if defined(__EMSCRIPTEN__)`, or the #else of their negations (host_import.h's EM_JS is one)
export function javascriptLines(source: string): number[] {
  const branches: (boolean | null)[] = []
  return source.split('\n').flatMap((line, index) => {
    const [, kind, condition = ''] =
      line.match(/^\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)$/) ?? []
    const emscripten = /^\s*(defined\s*\(\s*)?__EMSCRIPTEN__(\s*\))?\s*$/
    const positive = condition.replace(/^\s*!/, '')
    if (kind === 'ifdef' || kind === 'if')
      branches.push(emscripten.test(positive) ? positive === condition : null)
    else if (kind === 'ifndef') branches.push(emscripten.test(condition) ? false : null)
    else if (kind === 'elif') branches[branches.length - 1] = null
    else if (kind === 'else') {
      const top = branches.at(-1)
      if (top != null) branches[branches.length - 1] = !top
    } else if (kind === 'endif') branches.pop()
    return !kind && !branches.includes(true) && javascript.test(line) ? [index + 1] : []
  })
}

const [command, ...rest] = process.argv.slice(2)
if (import.meta.main && !command) {
  const failing: string[] = []
  const walk = (dir: string) => {
    for (const name of readdirSync(dir)) {
      const path = join(dir, name)
      const local = relative(native, path)
      if (statSync(path).isDirectory()) {
        if (local !== 'third_party') walk(path)
      } else if (/\.(cpp|cc|h|hpp|inc|mm)$/.test(name)) {
        const lines = javascriptLines(readFileSync(path, 'utf8'))
        if (lines.length) failing.push(`${local}:${lines.join(',')}`)
      }
    }
  }
  walk(native)
  for (const file of failing) console.log(`names a javascript value: ${file}`)
  process.exit(failing.length ? 1 : 0)
} else if (import.meta.main && command === 'check') {
  const core = rest.includes('--core')
    ? rest[rest.indexOf('--core') + 1]
    : process.env.PEACH_NATIVE_CORE
  if (!core || !existsSync(join(core, 'compile-flags.json')))
    throw new Error(
      'pass --core <dir holding compile-flags.json from a native library build>',
    )
  const built: { compiler: string; flags: string[] } = JSON.parse(
    readFileSync(join(core, 'compile-flags.json'), 'utf8'),
  )
  const { compiler } = built
  // the library may come from another checkout: compile against this tree's headers
  const builder = resolve(built.flags[built.flags.indexOf('-include') + 1]!, '../../..')
  const flags = built.flags.map((flag) => flag.replace(builder, resolve(here, '../..')))
  const files = rest.filter(
    (arg, index) => arg !== '--core' && rest[index - 1] !== '--core',
  )
  const emcc = join(
    flags.find((flag) => flag.endsWith('/skia'))!.slice(2),
    'third_party/externals/emsdk/upstream/emscripten/em++',
  )
  const objects = mkdtempSync(join(tmpdir(), 'peach-native-gate-'))
  let failed = 0
  for (const file of files) {
    const path = join(native, file)
    const problems: string[] = []
    const text = readFileSync(path, 'utf8')
    if (javascriptLines(text).length)
      problems.push('still names a javascript value or binding')
    // on wasm a host import's argument names become javascript parameter names
    for (const [, name] of text.matchAll(hostImportArguments))
      problems.push(
        `host import ${name} has an argument named after a javascript keyword`,
      )
    if (/\.(cpp|cc)$/.test(file)) {
      const object = join(objects, file.replaceAll('/', '-') + '.o')
      const compiled = spawnSync(compiler, [...flags, '-w', '-c', path, '-o', object], {
        encoding: 'utf8',
        windowsHide: true,
      })
      if (compiled.status !== 0)
        problems.push(
          'native compile failed:\n' +
            compiled.stderr.split('\n').slice(0, 12).join('\n'),
        )
      else if (
        /emscripten/.test(
          execFileSync('nm', ['-u', object], { encoding: 'utf8', windowsHide: true }),
        )
      )
        problems.push('native object needs an emscripten symbol')
      if (existsSync(emcc)) {
        const wasm = spawnSync(
          emcc,
          flags
            .filter(
              (flag) =>
                !/PEACH_CORE_ABI|PEACH_CORE_GPU|closure$|prelude\.h$|^-include$|dawn/.test(
                  flag,
                ),
            )
            .concat('-w', '-fsyntax-only', path),
          { encoding: 'utf8', windowsHide: true },
        )
        if (wasm.status !== 0)
          problems.push(
            'wasm compile failed:\n' + wasm.stderr.split('\n').slice(0, 12).join('\n'),
          )
      }
    }
    if (problems.length) failed++
    console.log(
      `${problems.length ? 'FAIL' : 'ok  '} ${file}${problems.map((p) => '\n  ' + p).join('')}`,
    )
  }
  console.log(`${files.length - failed} of ${files.length} files are native`)
  process.exit(failed ? 1 : 0)
} else if (import.meta.main && command === 'host-imports') {
  const allowJsInvoke = rest.includes('--allow-js-invoke')
  const inputs = rest.filter((arg) => arg !== '--allow-js-invoke')
  if (!inputs.length) {
    throw new Error(
      'usage: native-gate.ts host-imports [--allow-js-invoke] <obj-or-archive-or-binary...>',
    )
  }
  const result = checkHostImports(inputs, { allowJsInvoke })
  const failure = formatHostImportGateFailure(result)
  if (failure) {
    console.error(failure)
    process.exit(1)
  }
  console.log(
    `host-import gate passed: ${result.required.length} required, ${result.defined.length} native answers, 0 missing, 0 pending stubs`,
  )
  process.exit(0)
} else if (import.meta.main)
  throw new Error(
    'usage: native-gate.ts [check <file...> --core <dir> | host-imports <files...>]',
  )
