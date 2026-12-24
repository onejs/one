import {
  copyFileSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { basename, dirname, isAbsolute, join, relative, resolve, sep } from 'node:path'
import { worldWasmArtifacts } from '../core-abi/world/wasmArtifacts.ts'
import {
  buildJobs,
  contentSha,
  depfilePaths,
  files,
  parallelLimit,
  recipeSha,
  resolveBuildersRoot,
  run,
  runAsync,
  sha,
} from './canvaskit-build-utils.ts'
import {
  assertWasmCustomSections,
  assertWasmSourceProtection,
} from './canvaskit-wasm-guard.ts'

export const worldWasmSources = (engine: string) => [
  join(engine, 'core-abi/gpu/web/direct_webgpu.cpp'),
  ...[
    'world',
    'web',
    'renderer',
    'interaction',
    'cull',
    'batches',
    'uploads',
    'frame_core',
    'animation',
  ].map((file) => join(engine, 'core-abi/world', file + '.cpp')),
]

const worldFeatureFunctions = {
  animation:
    /(^peach_web_world_(?:animation_asset|animate)$|peach::world::animation::|^peach::world::(?:Animator::(?:palette|tick|asset|find)|Renderer::uploadSkins)\\28)/,
  effects:
    /(peach::world::(?:effectAssets|parseOutputs|oceanWaveAssets)<|^peach::world::Renderer::(?:collectEffects|drawEffects|ensureEffectTargets|encodeMotion|captureMotion|encodeOcean)\\28)/,
  particles:
    /(peach::world::computeAssets<|^peach::world::Renderer::(?:syncParticles|simulateParticles|runComputes|runKernels|syncCounts)\\28)/,
  environment:
    /(peach::world::environmentAssets<|^peach::world::Renderer::(?:bindEnvironment|captureProbes)\\28)/,
  lighting: /^peach::world::Renderer::(?:collectAreaLights|drawDepthOverlays)\\28/,
}
export const worldFeatures = [
  'animation',
  'effects',
  'particles',
  'environment',
  'lighting',
] as const satisfies readonly (keyof typeof worldFeatureFunctions)[]

interface WorldCacheManifest {
  version: 1
  key: string
  deps: Record<string, string>
  artifacts: Record<string, string>
}

function worldCacheRoot(): string {
  return join(resolveBuildersRoot(), 'canvaskit/world-wasm-cache')
}

function hashDirectoryEntries(dir: string): [string, string | null][] {
  if (!existsSync(dir)) return []
  return files(dir).map((file) => [relative(dir, file), contentSha(file)])
}

function encodeWorldDep(abs: string, engine: string, port: string): string | null {
  const relEngine = relative(engine, abs)
  if (
    relEngine &&
    relEngine !== '..' &&
    !relEngine.startsWith('..' + sep) &&
    !isAbsolute(relEngine)
  )
    return `engine:${relEngine}`
  const relPort = relative(port, abs)
  if (
    relPort &&
    relPort !== '..' &&
    !relPort.startsWith('..' + sep) &&
    !isAbsolute(relPort)
  )
    return `port:${relPort}`
  return null
}

function decodeWorldDep(encoded: string, engine: string, port: string): string | null {
  if (encoded.startsWith('engine:')) return join(engine, encoded.slice('engine:'.length))
  if (encoded.startsWith('port:')) return join(port, encoded.slice('port:'.length))
  return null
}

function tryRestoreWorldCache(
  cacheDir: string,
  expectedKey: string,
  engine: string,
  port: string,
  area: string,
): boolean {
  const manifestPath = join(cacheDir, 'manifest.json')
  if (!existsSync(manifestPath)) return false
  let manifest: unknown
  try {
    manifest = JSON.parse(readFileSync(manifestPath, 'utf8'))
  } catch {
    return false
  }
  if (
    !manifest ||
    typeof manifest !== 'object' ||
    Array.isArray(manifest) ||
    Reflect.get(manifest, 'version') !== 1 ||
    Reflect.get(manifest, 'key') !== expectedKey
  )
    return false
  const deps: unknown = Reflect.get(manifest, 'deps')
  const artifacts: unknown = Reflect.get(manifest, 'artifacts')
  if (
    !deps ||
    typeof deps !== 'object' ||
    Array.isArray(deps) ||
    !artifacts ||
    typeof artifacts !== 'object' ||
    Array.isArray(artifacts)
  )
    return false
  for (const [encoded, expectedSha] of Object.entries(deps)) {
    if (typeof expectedSha !== 'string') return false
    const resolved = decodeWorldDep(encoded, engine, port)
    if (!resolved || contentSha(resolved) !== expectedSha) return false
  }
  const artifactNames = worldWasmArtifacts.map(([, , file]) => file)
  for (const file of artifactNames) {
    const expectedSha: unknown = Reflect.get(artifacts, file)
    if (typeof expectedSha !== 'string') return false
    if (contentSha(join(cacheDir, file)) !== expectedSha) return false
  }
  for (const file of artifactNames) {
    copyFileSync(join(cacheDir, file), join(area, file))
  }
  return true
}

function storeWorldCache(
  cacheRoot: string,
  cacheDir: string,
  key: string,
  deps: Record<string, string>,
  area: string,
): void {
  mkdirSync(cacheRoot, { recursive: true })
  const stage = mkdtempSync(join(cacheRoot, '.stage-'))
  try {
    const artifacts: Record<string, string> = {}
    for (const [, , file] of worldWasmArtifacts) {
      const src = join(area, file)
      const bytes = readFileSync(src)
      artifacts[file] = sha(bytes)
      writeFileSync(join(stage, file), bytes)
    }
    const manifest: WorldCacheManifest = { version: 1, key, deps, artifacts }
    writeFileSync(join(stage, 'manifest.json'), JSON.stringify(manifest, null, 2) + '\n')
    try {
      renameSync(stage, cacheDir)
    } catch (error) {
      if (!existsSync(cacheDir)) throw error
    }
  } finally {
    rmSync(stage, { recursive: true, force: true })
  }
}

export async function buildWorldWasm(
  emcc: string,
  port: string,
  engine: string,
  area: string,
  run: (args: string[]) => void,
) {
  const started = performance.now()
  const resolvedEngine = resolve(engine)
  const resolvedPort = resolve(port)
  const [binding, ...sources] = worldWasmSources(resolvedEngine)
  const flags = [
    '-std=c++20',
    '-Oz',
    '-DNDEBUG',
    '-fno-exceptions',
    '-fno-rtti',
    '-matomics',
    '-mbulk-memory',
    '-mreference-types',
    '-I' + join(resolvedPort, 'webgpu/include'),
    '-I' + join(resolvedPort, 'webgpu_cpp/include'),
  ]
  const cacheKey = sha(
    JSON.stringify({
      version: 'world-wasm-v1',
      recipe: recipeSha(emcc),
      binding: contentSha(binding),
      worldHeader: contentSha(join(resolvedEngine, 'core-abi/peach_core_world.h')),
      worldDir: hashDirectoryEntries(join(resolvedEngine, 'core-abi/world')),
      webgpuInclude: hashDirectoryEntries(join(resolvedPort, 'webgpu/include')),
      webgpuCppInclude: hashDirectoryEntries(join(resolvedPort, 'webgpu_cpp/include')),
      artifacts: worldWasmArtifacts,
    }),
  ).slice(0, 32)
  const cacheRoot = worldCacheRoot()
  const cacheDir = join(cacheRoot, cacheKey)
  if (tryRestoreWorldCache(cacheDir, cacheKey, resolvedEngine, resolvedPort, area)) {
    console.log(
      `CanvasKit phase: world wasm restored from cache (${Math.round(performance.now() - started)}ms)`,
    )
    return
  }

  // llvm's lto cannot relocate the externref registry in the browser gpu binding.
  // compile directly (not via compileOnce, which appends its own -MF) so every
  // unit writes its own depfile for transitive-header cache soundness.
  const gpu = join(area, 'world-webgpu.o')
  const gpuDep = gpu + '.d'
  const depfiles = [gpuDep]
  const worldObjects: string[] = []
  const compileJobs: string[][] = [
    [emcc, ...flags, '-MD', '-MF', gpuDep, '-c', binding, '-o', gpu],
  ]
  for (const source of sources) {
    const obj = join(area, `world-${basename(source, '.cpp')}.o`)
    const dep = obj + '.d'
    compileJobs.push([
      emcc,
      ...flags,
      '-flto',
      '-MD',
      '-MF',
      dep,
      '-c',
      source,
      '-o',
      obj,
    ])
    worldObjects.push(obj)
    depfiles.push(dep)
  }
  await parallelLimit(buildJobs(), compileJobs, (compileArgs) =>
    runAsync(compileArgs, area),
  )
  const base = join(area, 'world')
  run([
    emcc,
    ...flags,
    '--oformat=bare',
    '-sALLOW_TABLE_GROWTH=1',
    '-flto',
    '-sDECLARE_ASM_MODULE_EXPORTS=0',
    '-sSHARED_MEMORY',
    '-sALLOW_MEMORY_GROWTH',
    '-sINITIAL_MEMORY=1048576',
    '-sMAXIMUM_MEMORY=1073741824',
    '-sMALLOC=emmalloc',
    '-sFILESYSTEM=0',
    '-sERROR_ON_UNDEFINED_SYMBOLS=0',
    '-sWARN_ON_UNDEFINED_SYMBOLS=0',
    '-Wl,--wrap=__wasi_clock_time_get',
    '--no-entry',
    '--profiling-funcs',
    '-sEXPORTED_FUNCTIONS=' +
      [
        '_malloc',
        '_free',
        '_peach_world_destroy',
        '_peach_world_add_column',
        '_peach_world_retain_column',
        '_peach_world_release_buffer',
        '_peach_world_buffer_data',
        '_peach_world_buffer_size',
        '_peach_world_grow',
        '_peach_world_commit_tick',
        '_peach_webgpu_bootstrap',
      ].join(','),
    ...worldObjects,
    gpu,
    '-o',
    base + '.wasm',
  ])
  const wasm = base + '.wasm'
  const binaryen = join(dirname(emcc), '../bin')
  run([
    join(binaryen, 'wasm-opt'),
    wasm,
    '-o',
    wasm,
    '--all-features',
    '--no-inline=*peach_web_world_animat*',
    '--no-inline=*peach::world::animation::*',
    '--no-inline=*peach::world::Animator::*',
    '--no-inline=*Renderer::uploadSkins*',
    '--no-inline=*effectAssets*',
    '--no-inline=*Renderer::collectEffects*',
    '--no-inline=*Renderer::drawEffects*',
    '--no-inline=*Renderer::ensureEffectTargets*',
    '--no-inline=*Renderer::encodeMotion*',
    '--no-inline=*Renderer::captureMotion*',
    '--no-inline=*Renderer::encodeOcean*',
    '--no-inline=*parseOutputs*',
    '--no-inline=*oceanWaveAssets*',
    '--no-inline=*Renderer::syncParticles*',
    '--no-inline=*Renderer::simulateParticles*',
    '--no-inline=*Renderer::runComputes*',
    '--no-inline=*Renderer::runKernels*',
    '--no-inline=*Renderer::syncCounts*',
    '--no-inline=*computeAssets*',
    '--no-inline=*environmentAssets*',
    '--no-inline=*Renderer::bindEnvironment*',
    '--no-inline=*Renderer::captureProbes*',
    '--no-inline=*Renderer::collectAreaLights*',
    '--no-inline=*Renderer::drawDepthOverlays*',
    '-Oz',
    '--merge-similar-functions',
    '--converge',
    '--strip-dwarf',
    '-g',
    '--strip-producers',
    '--strip-target-features',
  ])
  splitWorld(binaryen, wasm, area, run)
  for (const [, , file] of worldWasmArtifacts) {
    const bytes = readFileSync(join(area, file))
    assertWasmCustomSections(file, bytes)
    assertWasmSourceProtection(file, bytes)
  }
  const deps: Record<string, string> = {}
  for (const depfile of depfiles) {
    if (!existsSync(depfile))
      throw new Error(`world wasm compile produced no depfile: ${depfile}`)
    for (const path of depfilePaths(depfile, area)) {
      const encoded = encodeWorldDep(path, resolvedEngine, resolvedPort)
      if (!encoded || encoded in deps) continue
      const digest = contentSha(path)
      if (digest) deps[encoded] = digest
    }
  }
  if (Object.keys(deps).length === 0)
    throw new Error('world wasm compile recorded zero engine/port dependencies')
  storeWorldCache(cacheRoot, cacheDir, cacheKey, deps, area)
  console.log(
    `CanvasKit phase: world wasm built and cached (${((performance.now() - started) / 1000).toFixed(1)}s, ${Object.keys(deps).length} deps)`,
  )
}

function splitWorld(
  binaryen: string,
  wasm: string,
  area: string,
  run: (args: string[]) => void,
) {
  const wat = join(area, 'world.wat')
  const primary = join(area, 'world-primary.wasm')
  const manifest = join(area, 'world-functions')
  run([join(binaryen, 'wasm-dis'), wasm, '--all-features', '-o', wat])
  const names = Array.from(
    readFileSync(wat, 'utf8').matchAll(/^ \(func \$([^ \n]+)/gm),
    ([, name]) => name,
  )
  const sections = worldFeatures.map((feature) => {
    const pattern = worldFeatureFunctions[feature]
    const selected = names.filter((name) => pattern.test(name))
    if (!selected.length)
      throw new Error('world ' + feature + ' functions are missing from the split link')
    return ['world-' + feature, ...selected].join('\n')
  })
  writeFileSync(manifest, sections.join('\n\n') + '\n')
  run([
    join(binaryen, 'wasm-split'),
    wasm,
    '--all-features',
    '--multi-split',
    '--manifest',
    manifest,
    '--out-prefix',
    area + '/',
    '-o',
    primary,
  ])
  renameSync(primary, wasm)
}

if (import.meta.main) {
  const [compiler, headers, work] = process.argv.slice(2)
  buildWorldWasm(compiler, headers, resolve(import.meta.dirname, '..'), work, run).catch(
    (error) => {
      console.error(error)
      process.exitCode = 1
    },
  )
}
