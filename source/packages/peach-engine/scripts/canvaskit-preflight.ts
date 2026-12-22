// validate all local build inputs and shipped artifacts before remote compilation.
import { createHash } from 'node:crypto'
import { cpSync, mkdirSync, readFileSync, realpathSync } from 'node:fs'
import { basename, dirname, join, relative, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { worldWasmArtifacts } from '../core-abi/world/wasmArtifacts.ts'
import { variants, productionArtifacts, recipePins } from './canvaskit-build-contract.ts'
import { capture, read, sha, nativeExports, files } from './canvaskit-build-utils.ts'
import {
  canvasKitRevisions,
  isCanvasKitBackend,
  nativeSourcesSha256,
  skiaSourcesSha256,
  produceCanvasKitManifest,
  canvasKitDeliveryNames,
  canvasKitArtifactFields,
  type CanvasKitBackend,
} from './canvaskit-manifest.ts'

// the in-repo tree compiles against the dependencies its DEPS names, so a host
// serves it only when its upstream checkout carries the same DEPS
export function canvasKitBuilderInputProbe(engine: string, variant: string): string {
  const backend = variant === 'profiling' ? 'graphite' : variant
  if (!isCanvasKitBackend(backend)) throw Error(`unknown CanvasKit variant: ${variant}`)
  const { skiaUpstreamRevision, emsdkRevision } = canvasKitRevisions(engine, backend)
  const deps = readFileSync(join(engine, 'skia/DEPS'))
  const depsBlob = createHash('sha1')
    .update(`blob ${deps.length}\0`)
    .update(deps)
    .digest('hex')
  return `builders_home="$HOME"
case "$builders_home" in
  */.agy-profiles/*) [ -d "\${builders_home%/.agy-profiles/*}/builders" ] && builders_home="\${builders_home%/.agy-profiles/*}" ;;
  */.gemini/agy-*) [ -d "\${builders_home%/.gemini/agy-*}/builders" ] && builders_home="\${builders_home%/.gemini/agy-*}" ;;
esac
skia="$(cd "$builders_home/builders/skia" 2>/dev/null && pwd -P || printf '%s' "$builders_home/builders/skia")"
if [ "$(git -C "$skia" rev-parse HEAD 2>/dev/null)" != "${skiaUpstreamRevision}" ] ||
   [ "$(git -C "$skia/third_party/externals/emsdk" rev-parse HEAD 2>/dev/null)" != "${emsdkRevision}" ]; then
  echo 'Skia inputs unavailable: provision upstream ${skiaUpstreamRevision} and emsdk ${emsdkRevision} at builders/skia' >&2
  exit 2
fi
if [ "$(git -C "$skia" rev-parse HEAD:DEPS)" != "${depsBlob}" ]; then
  echo 'packages/peach-engine/skia/DEPS differs from upstream ${skiaUpstreamRevision}: move skiaUpstreamRevision with the tree' >&2
  exit 2
fi`
}

function record(value: unknown, label: string): Record<string, unknown> {
  if (!value || typeof value !== 'object' || Array.isArray(value))
    throw Error(label + ': expected a JSON object')
  return Object.fromEntries(Object.entries(value))
}

function exactKeys(value: Record<string, unknown>, keys: string[], label: string) {
  if (JSON.stringify(Object.keys(value).sort()) !== JSON.stringify(keys.sort()))
    throw Error(label + ': unexpected fields')
}

function digest(value: unknown, label: string): string {
  if (typeof value !== 'string' || !/^[a-f0-9]{64}$/.test(value))
    throw Error(label + ': expected a SHA256 digest')
  return value
}

// measurement baselines are ignored artifacts, carried through explicit inputs.
export function copyMeasurementManifests(source: string, destination: string) {
  mkdirSync(destination, { recursive: true })
  for (const variant of variants) {
    const name = `canvaskit-${variant}.json`
    cpSync(join(source, name), join(destination, name))
  }
}

// measurement source and shipped artifact identities are checked separately.
export function measurementInput(
  root: string,
  encoded: string,
  expectedBackend?: string,
) {
  if (!encoded || encoded.length > 2048) throw Error('invalid measurement input size')
  const data = Buffer.from(encoded, 'base64')
  if (data.toString('base64') !== encoded)
    throw Error('measurement input must use canonical base64')
  const value = record(JSON.parse(data.toString('utf8')), 'measurement input')
  exactKeys(
    value,
    [
      'schema',
      'kind',
      'backend',
      'candidateNativeSourcesSha256',
      'baselineNativeSourcesSha256',
      'candidateSkiaSourcesSha256',
      'baselineManifestSha256',
    ],
    'measurement input',
  )
  if (value.schema !== 3 || value.kind !== 'measurement' || value.backend !== 'graphite')
    throw Error('expected schema 3 Graphite measurement input')
  const backend: CanvasKitBackend = value.backend
  if (expectedBackend && backend !== expectedBackend)
    throw Error('measurement backend does not match dispatcher')
  const candidate = digest(value.candidateNativeSourcesSha256, 'candidate native sources')
  const baseline = digest(value.baselineNativeSourcesSha256, 'baseline native sources')
  const candidateSkiaSources = skiaSourcesSha256(root)
  const manifests = record(value.baselineManifestSha256, 'baseline manifests')
  exactKeys(manifests, [...variants], 'baseline manifests')
  for (const variant of variants) {
    const path = join(root, 'vendor', `canvaskit-${variant}.json`)
    if (sha(readFileSync(path)) !== digest(manifests[variant], variant + ' manifest'))
      throw Error(variant + ' baseline manifest hash mismatch')
    const manifest = record(JSON.parse(read(path)), variant + ' manifest')
    if (digest(manifest.nativeSourcesSha256, variant + ' native sources') !== baseline)
      throw Error(variant + ' baseline native source hash mismatch')
  }
  if (nativeSourcesSha256(root) !== candidate)
    throw Error('measurement candidate native source hash mismatch')
  if (value.candidateSkiaSourcesSha256 !== candidateSkiaSources)
    throw Error('measurement candidate Skia source hash mismatch')
  return {
    schema: 3,
    kind: 'measurement',
    backend,
    candidateNativeSourcesSha256: candidate,
    baselineNativeSourcesSha256: baseline,
    candidateSkiaSourcesSha256: candidateSkiaSources,
    baselineManifestSha256: manifests,
  }
}

export function assertCanvasKitNativeSources(
  root: string,
  value: unknown,
  label: string,
) {
  const source = record(value, label + ' source')
  const walk = record(source.paintWalk, label + ' paint source')
  const native = record(walk.nativeSourceSha256, label + ' native sources')
  const paths = files(join(root, 'native'))
  exactKeys(
    native,
    paths.map((path) => relative(root, path)),
    label + ' native sources',
  )
  for (const path of paths) {
    if (native[relative(root, path)] !== sha(readFileSync(path)))
      throw Error(
        label + ' produced native source hash mismatch: ' + relative(root, path),
      )
  }
}

// one delivery reader selects the declared backend for every runtime consumer.
export function measurementArtifacts(
  root: string,
  directory?: string,
  expectedBackend?: string,
) {
  if (!directory) return undefined
  // rolldown resolves aliased measurement paths through symlinks (e.g. /tmp, ~/.scratch),
  // so canonicalize the delivery root so tenant boot chunk checks match module ids.
  const delivery = realpathSync(resolve(root, directory))
  const input = measurementInput(
    root,
    readFileSync(join(delivery, 'measurement-input.json')).toString('base64'),
    expectedBackend,
  )
  const manifestPath = join(delivery, 'canvaskit-' + input.backend + '.json')
  const manifest = record(JSON.parse(read(manifestPath)), 'measurement artifact manifest')
  const source = record(
    JSON.parse(read(join(delivery, 'source.json'))),
    'measurement source',
  )
  if (source.backend !== input.backend) throw Error('measurement source backend mismatch')
  assertCanvasKitNativeSources(root, source, 'measurement')
  const names = canvasKitDeliveryNames(input.backend)
  const produced = produceCanvasKitManifest(root, input.backend, (field) => {
    const name = Object.entries(names).find(([key]) => key === field)?.[1]
    if (!name) throw Error('no measurement delivery name for ' + field)
    return join(delivery, name)
  })
  if (
    source.skiaSourcesSha256 !== produced.skiaSourcesSha256 ||
    source.emsdkRevision !== produced.emsdkRevision ||
    source.builderSha256 !== produced.skottieRecipeSha256
  )
    throw Error('measurement producer inputs mismatch')
  for (const field of new Set([...Object.keys(manifest), ...Object.keys(produced)])) {
    if (field.endsWith('GzipBytes')) {
      if (!Number.isSafeInteger(manifest[field]) || Number(manifest[field]) <= 0)
        throw Error('invalid measurement artifact size: ' + field)
      continue
    }
    if (manifest[field] !== produced[field])
      throw Error('measurement artifact mismatch: ' + field)
  }
  // vite fingerprints bundled services; the html manifest only names root artifacts.
  const artifactHashes = Object.fromEntries(
    canvasKitArtifactFields(input.backend)
      .filter(
        ([field]) =>
          field === 'wasm' ||
          field === 'skottieWasm' ||
          field === 'gifWasm' ||
          field === 'riveWasm' ||
          field === 'usdWasm' ||
          field === 'pdfWasm' ||
          worldWasmArtifacts.some(([, worldField]) => field === worldField) ||
          field === 'textData',
      )
      .map(([field, path]) => [
        basename(path),
        digest(produced[field + 'Sha256'], field + ' artifact'),
      ]),
  )
  return { ...input, root: delivery, manifestPath, artifactHashes }
}

function preflight() {
  const root = resolve(
    process.argv.find((arg) => arg.startsWith('--engine='))?.slice(9) ??
      process.argv.slice(2).find((arg) => !arg.startsWith('--')) ??
      join(dirname(fileURLToPath(import.meta.url)), '..'),
  )
  const builderProbe = process.argv.find((arg) => arg.startsWith('--builder-probe='))
  if (builderProbe) {
    process.stdout.write(canvasKitBuilderInputProbe(root, builderProbe.slice(16)))
    return
  }
  const repo = resolve(root, '../..')
  const measurementArgs = process.argv.filter((arg) =>
    arg.startsWith('--measurement-input'),
  )
  const capturePipelines = process.argv.includes('--capture')
  const backend = process.argv.find((arg) => arg.startsWith('--backend='))?.slice(10)
  if (backend !== undefined && !isCanvasKitBackend(backend))
    throw Error('invalid preflight backend')
  if (backend && (capturePipelines || measurementArgs.length))
    throw Error('a worker preflight cannot qualify capture or measurement bundles')
  const backends = backend ? [backend] : variants
  if (
    capturePipelines &&
    (process.argv.includes('--build') ||
      process.argv.includes('--changed') ||
      measurementArgs.length > 0)
  )
    throw Error('--capture requires a complete produced-backend preflight')
  if (
    measurementArgs.length > 1 ||
    measurementArgs.some((arg) => !arg.startsWith('--measurement-input=')) ||
    (measurementArgs.length && process.argv.includes('--changed'))
  )
    throw Error('measurement input must be supplied once to a complete preflight')
  const measurement = measurementArgs.length
    ? measurementInput(
        root,
        measurementArgs[0].slice('--measurement-input='.length),
        process.argv
          .find((arg) => arg.startsWith('--measurement-backend='))
          ?.split('=')[1],
      )
    : undefined
  if (process.argv.includes('--changed')) {
    const base = capture(['git', 'merge-base', 'HEAD', 'origin/main'], repo).trim()
    const roots = [
      'packages/peach-engine/native/',
      'packages/peach-engine/vendor/',
      'packages/peach-engine/scripts/',
    ]
    const paths = [
      capture(['git', 'diff', '--name-only', '--no-renames', base, '--', ...roots], repo),
      capture(['git', 'diff', '--cached', '--name-only', '--', ...roots], repo),
      capture(
        ['git', 'ls-files', '--others', '--exclude-standard', '--', ...roots],
        repo,
      ),
    ]
      .join('\n')
      .split('\n')
    if (
      !paths.some((path) =>
        /^packages\/peach-engine\/(native\/|vendor\/(canvaskit-|peach-warm-manifest)|scripts\/.*(?:canvaskit|hidden-symbols|expose-stack|hash-native))/.test(
          path,
        ),
      )
    )
      process.exit(0)
  }
  const problems: string[] = []
  function attempt(label: string, action: () => void) {
    try {
      action()
    } catch (error) {
      problems.push(
        label + ': ' + (error instanceof Error ? error.message : String(error)),
      )
    }
  }
  function requireThat(condition: unknown, message: string): asserts condition {
    if (!condition) throw Error(message)
  }
  function object(path: string): Record<string, unknown> {
    const value: unknown = JSON.parse(read(path))
    requireThat(
      value && typeof value === 'object' && !Array.isArray(value),
      'expected a JSON object',
    )
    return Object.fromEntries(Object.entries(value))
  }
  function pin(
    manifest: Record<string, unknown>,
    field: string,
    hashLength = 64,
  ): string {
    const value = manifest[field]
    requireThat(
      typeof value === 'string' && new RegExp(`^[a-f0-9]{${hashLength}}$`).test(value),
      'missing or invalid ' + field,
    )
    return value
  }
  function checkFile(manifest: Record<string, unknown>, field: string, path: string) {
    const expected = pin(manifest, field),
      actual = sha(readFileSync(path))
    requireThat(
      actual === expected,
      `${field} mismatch for ${relative(root, path)}: expected ${expected}, got ${actual}`,
    )
  }
  attempt('native source lists', () => {
    const lists = read(join(root, 'native/sources.gni'))
    const names = new Set<string>()
    const assignments = [...lists.matchAll(/^(\w+)\s*=\s*\[/gm)]
    const blocks = [...lists.matchAll(/^(\w+)\s*=\s*\[([^\[\]]*)\]/gm)]
    requireThat(blocks.length === assignments.length, 'unclosed native source list')
    for (const [, name, body] of blocks) {
      requireThat(!names.has(name!), `duplicate source list ${name}`)
      names.add(name!)
      const sources = [...body!.matchAll(/^\s*"([^"]+)"/gm)].map((entry) => entry[1])
      requireThat(new Set(sources).size === sources.length, `duplicate source in ${name}`)
    }
  })
  const manifests = new Map<string, Record<string, unknown>>()
  for (const variant of backends) {
    requireThat(isCanvasKitBackend(variant), 'unknown variant ' + variant)
    let revisions: Record<string, string> = {}
    attempt(variant + ' revisions', () => {
      revisions = canvasKitRevisions(root, variant)
    })
    const builderPath = join(root, 'scripts', `build-canvaskit-${variant}.sh`)
    let builder = ''
    attempt(variant + ' builder', () => {
      builder = read(builderPath)
    })
    // shell revision reads are part of the contract, so a new read cannot escape validation.
    for (const [, field] of builder.matchAll(/revision_field\s+([A-Za-z0-9_]+)/g))
      attempt(variant + ' ' + field, () =>
        requireThat(field in revisions, 'builder reads a revision the pins omit'),
      )
    // a build produces the manifest; everything else ships one, which must be
    // exactly what its inputs and artifacts produce now.
    if (!process.argv.includes('--build'))
      attempt(variant + ' manifest', () => {
        const manifest = object(join(root, 'vendor', `canvaskit-${variant}.json`))
        manifests.set(variant, manifest)
        const produced: Record<string, unknown> = produceCanvasKitManifest(root, variant)
        if (measurement) {
          // the authenticated baseline was built by its own recipes; the candidate validates its current recipes separately.
          const recipes = Object.keys(manifest).filter((field) =>
            field.endsWith('RecipeSha256'),
          )
          for (const field of new Set([...Object.keys(recipePins), ...recipes])) {
            if (field in manifest) produced[field] = manifest[field]
            else delete produced[field]
          }
          produced.nativeSourcesSha256 = measurement.baselineNativeSourcesSha256
          produced.skiaSourcesSha256 = manifest.skiaSourcesSha256
          if ('directWebGpuSha256' in manifest)
            produced.directWebGpuSha256 = manifest.directWebGpuSha256
          else delete produced.directWebGpuSha256
          // the baseline manifests bind their own revisions and artifact bytes.
          for (const field of Object.keys(revisions)) {
            if (field in manifest) produced[field] = manifest[field]
            else delete produced[field]
          }
          if ('sourcePatchSha256' in manifest)
            produced.sourcePatchSha256 = manifest.sourcePatchSha256
        }
        const fields = [...new Set([...Object.keys(manifest), ...Object.keys(produced)])]
        // gzip size depends on the runtime's zlib, not only the artifact bytes the
        // sha already binds, so only its presence is reproducible here.
        const stale = fields.filter((field) =>
          field.endsWith('GzipBytes') && field in produced
            ? !Number.isSafeInteger(manifest[field]) || Number(manifest[field]) <= 0
            : manifest[field] !== produced[field],
        )
        requireThat(
          !stale.length,
          stale
            .map(
              (field) =>
                `${field}: shipped ${manifest[field]}, produced ${produced[field]}`,
            )
            .join('; ') +
            "; materialize this checkout's bundle (native-artifacts.ts --ensure) or build it",
        )
      })
    attempt(variant + ' artifact delivery', () => {
      const canonical = new Set(
        productionArtifacts(variant).map(([, destination]) => destination),
      )
      requireThat(
        builder.includes('node "${SCRIPT_ROOT}/canvaskit-skottie-build.ts"'),
        'builder must run the node recipe',
      )
      requireThat(
        builder.includes('"${OUTPUT_ROOT}/out" "${OUTPUT_ROOT}/out"'),
        'recipe must deliver directly to the builder output directory',
      )
      // old split copies duplicate recipe ownership and can name a nonexistent output.
      requireThat(
        !/\bcp\s+[^\n]*\/split\//.test(builder),
        'builder copies a split artifact instead of using recipe delivery',
      )
      for (const match of builder.matchAll(
        /(?:shasum -a 256|wc -c <)\s+"\$\{OUTPUT_ROOT\}(?:\/out)?\/([^"$]+)"/g,
      ))
        requireThat(
          canonical.has(match[1]),
          'builder reads an artifact the recipe does not produce: ' + match[1],
        )
    })
  }
  attempt('paired native exports', () => {
    const recipe = read(join(root, 'scripts/canvaskit-skottie-build.ts'))
    requireThat(
      recipe.includes("...nativeExports(join(engine, 'native'"),
      'paired link must derive EMSCRIPTEN_KEEPALIVE exports from native/',
    )
    requireThat(
      !/(?:text_exports|raster_exports|textExports|rasterExports)\s*=/.test(recipe),
      'paired link contains a hand-kept native export list',
    )
    const exports = nativeExports(join(root, 'native'))
    requireThat(exports.length > 0, 'no native KEEPALIVE definitions found')
    const valid = new Set([
      ...exports,
      '_malloc',
      '_free',
      '_peach_skottie_imports',
      '_peach_gif_imports',
      '_peach_rive_imports',
      '_peach_usd_imports',
    ])
    for (const match of recipe.matchAll(/['"](_peach_[a-zA-Z0-9_]+)['"]/g))
      requireThat(
        valid.has(match[1]),
        'recipe names a removed native export: ' + match[1],
      )
  })
  let warm: Record<string, unknown> = {}
  attempt('warm manifest', () => {
    warm = object(join(root, 'vendor/peach-warm-manifest.json'))
  })
  attempt('warm manifest schema', () =>
    requireThat(warm.schema === 3, 'missing schema 3'),
  )
  // capture verifies every produced artifact while replacing the old binding.
  // release builds still require that binding to name the shipped wasm.
  if (
    !process.argv.includes('--build') &&
    !capturePipelines &&
    (!backend || backend === 'graphite')
  ) {
    attempt('warm corpus wasm binding', () => {
      const graphite = manifests.get('graphite')
      requireThat(graphite, 'graphite manifest unavailable')
      const binding = object(join(root, 'vendor/peach-warm-binding.json'))
      requireThat(
        pin(binding, 'corpusSha256') === pin(warm, 'corpusSha256') &&
          pin(binding, 'wasmSha256') === pin(graphite, 'wasmSha256'),
        'the bundle binding must name the committed corpus and the shipped graphite wasm; bind it (peach-warm-manifest.ts --bind) or recapture',
      )
    })
  }
  attempt('warm manifest corpus hash', () =>
    checkFile(
      warm,
      'corpusSha256',
      join(root, 'vendor/canvaskit-graphite-pipelines.bin'),
    ),
  )

  if (problems.length) {
    console.error(
      'CanvasKit preflight failed:\n' +
        problems.map((problem) => '  - ' + problem).join('\n'),
    )
    process.exit(1)
  }
  console.log(
    measurement
      ? 'CanvasKit measurement preflight: candidate native inputs and unchanged shipped baseline verified; output is measurement only'
      : backend
        ? `CanvasKit ${backend} worker preflight: recipes, native inputs and selected artifacts match`
        : capturePipelines
          ? 'CanvasKit capture preflight: all produced backends match; pipeline binding remains unqualified'
          : 'CanvasKit preflight: all recipes, native inputs, deliveries and shipped artifacts match',
  )
}

if (import.meta.main) preflight()
