import {
  copyFileSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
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

// a published game asks only for the modules its own version knew, so a function that a released
// base module had never moves into one of these
const worldFeatureFunctions = {
  animation:
    /(^peach_web_world_(?:animation_asset|animate)$|peach::world::animation::|^peach::world::(?:Animator::(?:palette|tick|asset|find)|Renderer::uploadSkins)\\28)/,
  effects:
    /(peach::world::(?:effectAssets|cameraMaterialAssets|parseOutputs|oceanWaveAssets)<|^peach::world::Renderer::(?:collectEffects|drawEffects|drawOpaqueEffects|effectFrame|drawCameraMaterial|ensureEffectTargets|encodeMotion|captureMotion|jitterProjection|drawTemporal|encodeOcean)\\28)/,
  particles:
    /(peach::world::computeAssets<|^peach::world::Renderer::(?:syncParticles|simulateParticles|pruneComputes|runComputes|collectKernels|encodeKernels|syncCounts|syncLevels|encodeLevels)\\28)/,
  environment:
    /(peach::world::environmentAssets<|^peach::world::Renderer::(?:bindEnvironment|captureProbes|updateLightProbes|relightProbes)\\28)/,
  lighting:
    /^peach::world::Renderer::(?:collectAreaLights|drawDepthOverlays|hideOccluded|captureOccluders|prepareSsr|captureSsr)\\28/,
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
  variants: string,
  key: string,
  deps: Record<string, string>,
  area: string,
): void {
  // transitive headers outside the source tree are known only after compilation.
  const cacheDir = join(variants, sha(JSON.stringify(deps)))
  mkdirSync(variants, { recursive: true })
  const stage = mkdtempSync(join(dirname(variants), '.stage-'))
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
      recipe: recipeSha(emcc, [
        'canvaskit-world-build.ts',
        'canvaskit-build-utils.ts',
        'canvaskit-wasm-guard.ts',
      ]),
      binding: contentSha(binding),
      worldHeader: contentSha(join(resolvedEngine, 'core-abi/peach_core_world.h')),
      worldDir: hashDirectoryEntries(join(resolvedEngine, 'core-abi/world')),
      webgpuInclude: hashDirectoryEntries(join(resolvedPort, 'webgpu/include')),
      webgpuCppInclude: hashDirectoryEntries(join(resolvedPort, 'webgpu_cpp/include')),
      artifacts: worldWasmArtifacts,
    }),
  ).slice(0, 32)
  const variants = join(worldCacheRoot(), cacheKey)
  if (
    existsSync(variants) &&
    readdirSync(variants).some((name) =>
      tryRestoreWorldCache(
        join(variants, name),
        cacheKey,
        resolvedEngine,
        resolvedPort,
        area,
      ),
    )
  ) {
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
    // a tail call from a split module into the base one kills the page on arm64e iOS WebKit.
    '--disable-tail-call',
    '--no-inline=*peach_web_world_animat*',
    '--no-inline=*peach::world::animation::*',
    '--no-inline=*peach::world::Animator::*',
    '--no-inline=*Renderer::uploadSkins*',
    '--no-inline=*effectAssets*',
    '--no-inline=*Renderer::collectEffects*',
    '--no-inline=*Renderer::drawEffects*',
    '--no-inline=*Renderer::drawOpaqueEffects*',
    '--no-inline=*Renderer::effectFrame*',
    '--no-inline=*Renderer::drawCameraMaterial*',
    '--no-inline=*cameraMaterialAssets*',
    '--no-inline=*Renderer::ensureEffectTargets*',
    '--no-inline=*Renderer::encodeMotion*',
    '--no-inline=*Renderer::captureMotion*',
    '--no-inline=*Renderer::encodeOcean*',
    '--no-inline=*parseOutputs*',
    '--no-inline=*oceanWaveAssets*',
    '--no-inline=*Renderer::syncParticles*',
    '--no-inline=*Renderer::simulateParticles*',
    '--no-inline=*Renderer::pruneComputes*',
    '--no-inline=*Renderer::runComputes*',
    '--no-inline=*Renderer::collectKernels*',
    '--no-inline=*Renderer::encodeKernels*',
    '--no-inline=*Renderer::syncCounts*',
    '--no-inline=*Renderer::syncLevels*',
    '--no-inline=*Renderer::hideOccluded*',
    '--no-inline=*Renderer::captureOccluders*',
    '--no-inline=*Renderer::jitterProjection*',
    '--no-inline=*Renderer::drawTemporal*',
    '--no-inline=*Renderer::encodeLevels*',
    '--no-inline=*computeAssets*',
    '--no-inline=*environmentAssets*',
    '--no-inline=*Renderer::bindEnvironment*',
    '--no-inline=*Renderer::captureProbes*',
    '--no-inline=*Renderer::updateLightProbes*',
    '--no-inline=*Renderer::relightProbes*',
    '--no-inline=*Renderer::collectAreaLights*',
    '--no-inline=*Renderer::drawDepthOverlays*',
    '--no-inline=*Renderer::prepareSsr*',
    '--no-inline=*Renderer::captureSsr*',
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
  storeWorldCache(variants, cacheKey, deps, area)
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
  const text = readFileSync(wat, 'utf8')
  const calls = new Map(
    Array.from(
      text.matchAll(/^ \(func \$([^ \n]+)([\s\S]*?)^ \)/gm),
      ([, name, body]) => [
        name!,
        Array.from(body!.matchAll(/call \$([^\s)]+)/g), ([, callee]) => callee!),
      ],
    ),
  )
  const owners = new Map<string, string>()
  for (const name of calls.keys())
    for (const feature of worldFeatures)
      if (worldFeatureFunctions[feature].test(name)) owners.set(name, feature)
  // the optimizer folds identical helpers of different features into one, which then has to stay
  // in the base module: a feature cannot call into another that may never load
  for (let moved = true; moved;) {
    moved = false
    for (const [name, callees] of calls)
      for (const callee of callees) {
        const owner = owners.get(callee)
        const caller = owners.get(name)
        if (!owner || owner === caller || (!caller && !callee.includes('lambda')))
          continue
        moved = owners.delete(callee)
      }
  }
  // what only one feature calls loads with it. the table, exports and references reach a function
  // without a call, so those stay
  const callers = new Map<string, Set<string>>()
  for (const [name, callees] of calls)
    for (const callee of callees) {
      const from = callers.get(callee) ?? new Set()
      callers.set(callee, from.add(name))
    }
  const referenced = new Set<string>()
  for (const [line] of text.matchAll(
    /^ \((?:elem|export|start) .*$|\(ref\.func [^)]*\)/gm,
  ))
    for (const [, name] of line.matchAll(/\$([^\s)]+)/g)) referenced.add(name!)
  for (let moved = true; moved;) {
    moved = false
    for (const [name, from] of callers) {
      if (owners.has(name) || referenced.has(name) || !calls.has(name)) continue
      const features = new Set(Array.from(from, (caller) => owners.get(caller)))
      const [feature] = features
      if (
        !feature ||
        features.size > 1 ||
        calls.get(name)!.some((callee) => (owners.get(callee) ?? feature) !== feature)
      )
        continue
      owners.set(name, feature)
      moved = true
    }
  }
  const sections = worldFeatures.map((feature) => {
    const selected = Array.from(owners.keys()).filter(
      (name) => owners.get(name) === feature,
    )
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
