import { spawn, spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { basename, dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { brotliCompressSync } from 'node:zlib'
import { mapLimit } from '../../../../src/helpers/mapLimit'
import { androidClang } from '../android/sdk'
import { cppChecks } from '../build/cpp-checks'
import { createObjectCompiler, nativeBuildJobs } from '../closure/objectCompiler'
import { wasmSkiaTree } from '../closure/wasmSkia'

const here = dirname(fileURLToPath(import.meta.url))
const mode = process.argv[2]
const output = process.argv[3]
const suppliedCompiler = process.argv[4]
if (
  !output ||
  !['native', 'ios', 'ios-simulator', 'android', 'android-x86_64', 'wasm'].includes(
    mode ?? '',
  )
)
  throw new Error(
    'usage: build.ts native|ios|ios-simulator|android|android-x86_64|wasm <output-directory> [compiler]',
  )
const out = resolve(output)
mkdirSync(out, { recursive: true })
function run(command: string, args: string[]): string {
  const result = spawnSync(command, args, { encoding: 'utf8', windowsHide: true })
  if (result.status !== 0) throw new Error(`${command}: ${result.error ?? result.stderr}`)
  return result.stdout.trim()
}
const wasm = mode === 'wasm'
const android =
  mode === 'android' || mode === 'android-x86_64'
    ? androidClang(process.env.ANDROID_NDK_HOME ?? '', mode)
    : undefined
const compiler =
  suppliedCompiler ??
  (wasm
    ? (process.env.EMXX ??
      join(wasmSkiaTree().skia, 'third_party/externals/emsdk/upstream/emscripten/em++'))
    : android
      ? android.cxx
      : 'clang++')
const target =
  mode === 'ios' || mode === 'ios-simulator'
    ? [
        '-target',
        mode === 'ios' ? 'arm64-apple-ios17.0' : 'arm64-apple-ios17.0-simulator',
        '-isysroot',
        run('xcrun', [
          '--sdk',
          mode === 'ios' ? 'iphoneos' : 'iphonesimulator',
          '--show-sdk-path',
        ]),
      ]
    : android
      ? [android.target]
      : []
const optimize = wasm ? ['-Oz', '-flto'] : ['-O2']
const flags = [
  '-std=c++20',
  ...cppChecks(false, mode === 'native' && !compiler.includes('clang') ? 'gcc' : 'clang'),
  ...(mode === 'native' && process.platform === 'linux' ? ['-D_GLIBCXX_ASSERTIONS'] : []),
  ...optimize,
  '-DNDEBUG',
  '-fPIC',
  '-fno-exceptions',
  '-fno-rtti',
  '-fvisibility=hidden',
  '-I' + out,
  ...target,
]
const sources = ['parser.cpp', 'highlight.cpp', 'markdown.cpp'].map((name) =>
  join(here, '../../native/core/markdown', name),
)
sources.push(
  ...['md4c.c', 'entity.c'].map((name) =>
    join(here, '../../native/third_party/md4c', name),
  ),
)
const compileObject = createObjectCompiler({
  output: out,
  repo: resolve(here, '../../../..'),
  compiler,
  version: run(compiler, ['--version']),
  mode,
  async run(command, args) {
    const child = spawn(command, args, {
      stdio: ['ignore', 'inherit', 'pipe'],
      windowsHide: true,
    })
    let stderr = ''
    child.stderr.on('data', (chunk) => (stderr += chunk))
    const status = await new Promise<number | null>((done) => child.on('close', done))
    if (status !== 0) throw new Error(`${command}: ${stderr}`)
  },
})
const objects = sources.map((source, index) => join(out, `${index}.o`))
await mapLimit(sources, nativeBuildJobs(), (source, index) =>
  compileObject(
    source,
    objects[index]!,
    source.endsWith('.c')
      ? [
          '-x',
          'c',
          '-std=c11',
          ...optimize,
          '-DNDEBUG',
          '-fPIC',
          '-fvisibility=hidden',
          ...target,
        ]
      : flags,
    [],
  ),
)
if (wasm) {
  const names = [
    ...readFileSync(
      join(here, '../../native/core/peach_core_markdown.h'),
      'utf8',
    ).matchAll(/\b(peach_markdown_\w+)\([^;{}]*\)\s*;/g),
  ].map((match) => '_' + match[1])
  const binary = join(out, 'markdown.wasm')
  run(compiler, [
    ...flags,
    ...objects,
    '-o',
    binary,
    '--no-entry',
    '-sSTANDALONE_WASM=1',
    '-sFILESYSTEM=0',
    '-sMALLOC=emmalloc',
    '-sWASM_BIGINT=1',
    '-sALLOW_MEMORY_GROWTH=1',
    '-sINITIAL_MEMORY=1MB',
    '-sSTACK_SIZE=256KB',
    '-sERROR_ON_UNDEFINED_SYMBOLS=0',
    '-sEXPORTED_FUNCTIONS=' + JSON.stringify([...names, '_malloc', '_free']),
  ])
  const bytes = readFileSync(binary)
  const compressed = brotliCompressSync(bytes)
  const budget = 60_000
  if (compressed.length > budget)
    throw new Error(`markdown chunk ${compressed.length} exceeds ${budget} brotli bytes`)
  writeFileSync(binary + '.br', compressed)
  writeFileSync(
    join(out, 'size.json'),
    JSON.stringify({ bytes: bytes.length, brotli: compressed.length, budget }) + '\n',
  )
  console.log(`${binary}: ${bytes.length} bytes, ${compressed.length} brotli`)
} else {
  const archive = join(out, 'libpeachmarkdown.a')
  const receipt = objects
    .map((object) => readFileSync(object + '.inputs', 'utf8'))
    .join('\n')
  if (
    !existsSync(archive) ||
    !existsSync(archive + '.inputs') ||
    readFileSync(archive + '.inputs', 'utf8') !== receipt
  ) {
    rmSync(archive, { force: true })
    const archiver = android ? join(dirname(compiler), basename(android.ar)) : 'ar'
    run(archiver, ['rcs', archive, ...objects])
    writeFileSync(archive + '.inputs', receipt)
  }
  console.log(archive)
}
