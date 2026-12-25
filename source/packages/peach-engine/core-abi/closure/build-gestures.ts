import { execFileSync, type ExecFileSyncOptions } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  renameSync,
  rmSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { brotliCompressSync, constants } from 'node:zlib'
import { oneBrowserKernelPaths } from '../../../one-bundler/src/browserKernels.ts'
import { canvasKitRevisions } from '../../scripts/canvaskit-manifest.ts'
import { prepareWebGpuPort } from '../../scripts/canvaskit-webgpu-port.ts'
import { worldFeatures, worldWasmSources } from '../../scripts/canvaskit-world-build.ts'
import { cppChecks } from '../build/cpp-checks.ts'
import { TIER1_GESTURES_BROTLI, WORLD_WASM_BROTLI } from '../web/tier-budgets.ts'
import { ktx2, physics, type GameLibrary } from '../world/libraries.ts'
import { wasmSkiaTree } from './wasmSkia.ts'

const here = import.meta.dirname
const engine = resolve(here, '../..')
const emscriptenVersion = '4.0.7'
const input = resolve(here, '../../native/core/input')
const gestureSources = [
  'gesture_arena.cpp',
  'gesture_arbitration.cpp',
  'gesture_arbitration_wasm.cpp',
].map((file) => join(input, file))
const listSources = ['list_policy.cpp', 'list_policy_wasm.cpp'].map((file) =>
  resolve(here, '../../native/core/list', file),
)

export function buildGestures() {
  const repo = resolve(here, '../../../..')
  const output = resolve(
    process.env.PEACH_CLOSURE_OUT ?? join(repo, 'scripts/tmp/peach-core-closure'),
    'wasm',
  )
  const tree = wasmSkiaTree()
  execFileSync('bash', [join(here, 'prepare-wasm.sh'), tree.root, '--headers-only'], {
    stdio: ['ignore', 2, 2],
    windowsHide: true,
  })
  linkGestures(
    emscriptenCompiler(join(tree.skia, 'third_party/externals/emsdk')),
    join(output, 'gestures.wasm'),
    [
      ...gestureSources,
      join(input, 'nested_scroll.cpp'),
      join(here, '../web/nested_module.cpp'),
    ],
  )
}

function buildBrowserKernel(
  name: 'gestures' | 'list-policy' | 'world' | GameLibrary['name'],
  sources: readonly string[],
  brotliBudget?: number,
  library?: GameLibrary,
) {
  const { emsdkRevision } = canvasKitRevisions(engine, 'headless')
  const cache = join(homedir(), 'builders/canvaskit', name)
  const hash = createHash('sha256')
  hash
    .update(readFileSync(join(here, 'build-gestures.ts')))
    .update(JSON.stringify(cppChecks()))
    .update(String(brotliBudget))
    .update(emsdkRevision)
  const visited = new Set<string>()
  function addInput(path: string) {
    if (visited.has(path)) return
    visited.add(path)
    const contents = readFileSync(path, 'utf8')
    hash.update(contents).update('\0')
    for (const [, include] of contents.matchAll(/^\s*#\s*include\s+"([^"]+)"/gm)) {
      const header = resolve(dirname(path), include)
      if (existsSync(header)) addInput(header)
    }
  }
  for (const path of sources) addInput(path)
  if (name === 'world') {
    addInput(join(engine, 'scripts/canvaskit-world-build.ts'))
    addInput(join(engine, 'core-abi/world/wasmArtifacts.ts'))
    addInput(join(engine, 'scripts/canvaskit-webgpu-port.ts'))
    addInput(join(engine, 'vendor/canvaskit-revisions.json'))
  }
  const directory = join(cache, hash.digest('hex'))
  const binary = join(directory, `${name}.wasm`)
  if (existsSync(binary)) return binary
  mkdirSync(directory, { recursive: true })
  const work = mkdtempSync(join(directory, 'build-'))
  try {
    const staged = join(work, `${name}.wasm`)
    const compiler =
      name === 'world'
        ? linkBrowserWorld(cache, work)
        : emscriptenCompiler(browserSdk(cache, emsdkRevision))
    const version = execFileSync(compiler, ['--version'], {
      encoding: 'utf8',
      windowsHide: true,
    })
    if (!version.includes(` ${emscriptenVersion} (`))
      throw new Error(
        `browser ${name} requires Emscripten ${emscriptenVersion}: ${compiler}`,
      )
    if (library) {
      library.build(work, [
        '-DCMAKE_TOOLCHAIN_FILE=' +
          join(dirname(compiler), 'cmake/Modules/Platform/Emscripten.cmake'),
      ])
    } else if (name === 'gestures' || name === 'list-policy')
      linkKernel(compiler, staged, sources, name, brotliBudget)
    if (name === 'world' || library) checkBudget(staged, name, brotliBudget)
    if (name === 'world')
      for (const feature of worldFeatures) {
        const filename = 'world-' + feature + '.wasm'
        renameSync(join(work, filename), join(directory, filename))
      }
    renameSync(staged, binary)
  } finally {
    rmSync(work, { recursive: true, force: true })
  }
  return binary
}

export function buildBrowserGestures() {
  return buildBrowserKernel('gestures', gestureSources, TIER1_GESTURES_BROTLI)
}

export function buildBrowserListPolicy() {
  return buildBrowserKernel('list-policy', listSources)
}

const oneSource = resolve(here, '../../../one-v3')

// the wasm kernels One imports as `<request>?url`. they exist only once built, so the
// release pack, the shell bundler and the compile store each place them through this table.
const buildWorld = () =>
  buildBrowserKernel('world', worldWasmSources(engine), WORLD_WASM_BROTLI)

const builders = new Map([
  ['gestures', buildBrowserGestures],
  ['list-policy', buildBrowserListPolicy],
  ['world', buildWorld],
  ...worldFeatures.map(
    (feature) =>
      [
        'world-' + feature,
        () => join(dirname(buildWorld()), 'world-' + feature + '.wasm'),
      ] as const,
  ),
  ...[physics, ktx2].map(
    (library) =>
      [
        library.name,
        () => buildBrowserKernel(library.name, library.inputs, undefined, library),
      ] as const,
  ),
])
export const oneBrowserKernels = oneBrowserKernelPaths.map(
  ({ name, module, request }) => ({
    name,
    request,
    module: join(oneSource, module),
    build: builders.get(name)!,
  }),
)

function linkBrowserWorld(cache: string, work: string) {
  const pins = canvasKitRevisions(engine, 'graphite')
  const tree = wasmSkiaTree()
  const compiler = emscriptenCompiler(join(tree.skia, 'third_party/externals/emsdk'))
  const headers = join(
    cache,
    `emdawnwebgpu-${pins.dawnRevision}-${pins.webgpuHeadersRevision}`,
  )
  if (!existsSync(headers) || !existsSync(compiler)) {
    execFileSync('bash', [join(here, 'prepare-wasm.sh'), tree.root, '--headers-only'], {
      stdio: ['ignore', 2, 2],
      windowsHide: true,
    })
    if (!existsSync(headers)) {
      const built = dirname(prepareWebGpuPort(tree.skia, join(work, 'port')).port)
      try {
        renameSync(built, headers)
      } catch (error) {
        if (!existsSync(headers)) throw error
      }
    }
  }
  // bundlers need a synchronous file path even on a cold parallel build.
  execFileSync(
    process.execPath,
    [join(engine, 'scripts/canvaskit-world-build.ts'), compiler, headers, work],
    { stdio: ['ignore', 2, 2], windowsHide: true },
  )
  return compiler
}

function browserSdk(cache: string, revision: string): string {
  const host =
    process.env.EMSDK ?? join(homedir(), 'builders/skia/third_party/externals/emsdk')
  if (existsSync(emscriptenCompiler(host))) return host
  const sdk = join(cache, `emsdk-${revision}`)
  if (existsSync(emscriptenCompiler(sdk))) return sdk
  const stage = mkdtempSync(join(cache, 'emsdk-setup-'))
  const options: ExecFileSyncOptions = {
    cwd: stage,
    stdio: ['ignore', 2, 2],
    windowsHide: true,
  }
  try {
    execFileSync('git', ['init', '--quiet'], options)
    execFileSync(
      'git',
      [
        'fetch',
        '--quiet',
        '--depth',
        '1',
        'https://github.com/emscripten-core/emsdk.git',
        revision,
      ],
      options,
    )
    execFileSync('git', ['checkout', '--quiet', '--detach', 'FETCH_HEAD'], options)
    const emsdk = join(stage, 'emsdk')
    // use the same compiler release as Skia's bin/activate-emsdk.
    execFileSync(emsdk, ['install', emscriptenVersion], options)
    execFileSync(emsdk, ['activate', emscriptenVersion], options)
    try {
      renameSync(stage, sdk)
    } catch (error) {
      if (!existsSync(emscriptenCompiler(sdk))) throw error
    }
  } finally {
    rmSync(stage, { recursive: true, force: true })
  }
  return sdk
}

function emscriptenCompiler(sdk: string) {
  return join(sdk, 'upstream/emscripten/em++')
}

function linkGestures(compiler: string, binary: string, sources: string[]) {
  linkKernel(compiler, binary, sources, 'gestures', TIER1_GESTURES_BROTLI)
}

function linkKernel(
  compiler: string,
  binary: string,
  sources: readonly string[],
  name: 'gestures' | 'list-policy',
  brotliBudget?: number,
) {
  mkdirSync(dirname(binary), { recursive: true })
  execFileSync(
    compiler,
    [
      '-std=c++20',
      ...cppChecks(),
      '-Oz',
      '-flto',
      '-fno-exceptions',
      '-fno-rtti',
      '-DNDEBUG',
      '-DPEACH_CORE_TRACE=0',
      name === 'gestures'
        ? '-DPEACH_GESTURE_STANDALONE=1'
        : '-DPEACH_BROWSER_LIST_STANDALONE=1',
      ...sources,
      '--no-entry',
      '-sSTANDALONE_WASM=1',
      '-sALLOW_MEMORY_GROWTH=1',
      '-sMALLOC=emmalloc',
      '-sFILESYSTEM=0',
      '-sERROR_ON_UNDEFINED_SYMBOLS=0',
      '-sWARN_ON_UNDEFINED_SYMBOLS=0',
      '-o',
      binary,
    ],
    {
      stdio: ['ignore', 2, 2],
      env: { ...process.env, NODE_OPTIONS: undefined },
      windowsHide: true,
    },
  )
  checkBudget(binary, name, brotliBudget)
}

function checkBudget(binary: string, name: string, brotliBudget?: number) {
  const bytes = readFileSync(binary)
  const brotli = brotliCompressSync(bytes, {
    params: { [constants.BROTLI_PARAM_QUALITY]: 11 },
  }).length
  console.error(`${name} core ${bytes.length} bytes, ${brotli} brotli bytes: ${binary}`)
  if (brotliBudget !== undefined && brotli > brotliBudget)
    throw new Error(`${name} core exceeds ${brotliBudget} brotli bytes`)
}

if (import.meta.main) {
  const kernel = oneBrowserKernels.find(
    ({ name }) => name === (process.argv[2] ?? 'gestures'),
  )
  if (!kernel) throw new Error(`unknown browser kernel ${process.argv[2]}`)
  console.log(kernel.build())
}
