import { randomUUID } from 'node:crypto'
import {
  cpSync,
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  realpathSync,
  renameSync,
  rmSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { cp, realpath, writeFile } from 'node:fs/promises'
import { isBuiltin } from 'node:module'
import { homedir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { relative } from '@one/bundler/host-paths'
import framework from '../../../packages/one-v3/package.json'
import { emitRepoDeclarationGraph } from '../../lib/emit-repo-declaration-graph'
import {
  hostCheckCacheDisabled,
  tryHitRecordedHostCheck,
  writeRecordedHostCheck,
} from '../../lib/host-check-stamp'

const repo = realpathSync(resolve(import.meta.dir, '../../..'))
const frameworkPath = 'packages/one-v3'
const frameworkDir = join(repo, frameworkPath)
const universal = frameworkPath + '/env/universal.d.ts'
const jsx = frameworkPath + '/src/jsx.d.ts'
const externalTypePackages = new Set(['bun', 'typegpu'])
const packedFramework = 'packages/one'
const packedSources =
  /^packages\/(?:one-v3|one-bundler|one-native-engine|one-route-manifest|one-runtime)\//

// the packed package names the framework's own folder after the package; the other
// source packages keep their workspace names
export function packedPath(path: string) {
  return path === frameworkPath || path.startsWith(frameworkPath + '/')
    ? packedFramework + path.slice(frameworkPath.length)
    : path
}

// a declaration the packed types carry beside the framework's own, which keeps its import
export function packsDeclaration(file: string) {
  return packedSources.test(relative(repo, file))
}

// whether a file sits in a node_modules folder nested below the package copied from source
export function isNestedModule(source: string, file: string) {
  return relative(source, file).split('/').includes('node_modules')
}

// the specifier a packed React declaration imports the packed csstype by
export function csstypeImport(declaration: string, output: string) {
  return relative(dirname(declaration), join(output, 'csstype/index.js'))
}

// the packed frameworkFiles module: the toolchain's one seam for finding framework
// files, answering repo-relative paths from the packed layout under `root` (a JS expression)
export function packedFrameworkFiles(root: string) {
  return `import { statSync } from 'node:fs'
import { join } from 'node:path'
const root = ${root}
export function frameworkFile(path) {
  const file = join(root, path.startsWith('${frameworkPath}/') ? '${packedFramework}' + path.slice(${frameworkPath.length}) : path)
  return process.platform === 'win32' ? file.replaceAll('\\\\', '/') : file
}
// the packed layout holds compiled .js; bun's resolver answers a lookup made during a
// build from that build's state, so the file is found directly
export function frameworkModule(path) {
  const file = frameworkFile(path)
  for (const candidate of [file + '.js', file, file + '/index.js'])
    if (statSync(candidate, { throwIfNoEntry: false })?.isFile()) return candidate
  throw new Error('Cannot find framework module ' + path)
}
`
}
const roots = [
  frameworkPath + '/env.d.ts',
  universal,
  frameworkPath + '/env/web.d.ts',
  frameworkPath + '/env/native.d.ts',
  frameworkPath + '/src/game/index.ts',
  frameworkPath + '/src/jsx-runtime.ts',
  frameworkPath + '/src/jsx-dev-runtime.ts',
]

// each package export that carries types, with its declaration under the emitted folder
export function oneTypeExports() {
  const types = new Map<string, string>()
  const sources = new Set<string>()
  const sourcePaths = new Map<string, string>()
  for (const [name, entry] of Object.entries(framework.exports)) {
    const targets: Record<string, string> =
      typeof entry === 'string' ? { default: entry } : entry
    const fallback = targets.default
    if (
      name === './package.json' ||
      name === './docs/*' ||
      name.startsWith('./tsconfig/')
    )
      continue
    if (fallback?.endsWith('.json')) continue
    const typeEntry = targets.types ?? fallback ?? Object.values(targets)[0]!
    const declarations = typeEntry.includes('*')
      ? [...new Bun.Glob(typeEntry.slice(2)).scanSync(frameworkDir)].sort()
      : [typeEntry.slice(2)]
    for (const file of declarations) sources.add(file)
    sourcePaths.set('one' + name.slice(1), join(frameworkDir, typeEntry.slice(2)))
    types.set(
      name,
      packedFramework + '/' + typeEntry.slice(2).replace(/(?<!\.d)\.tsx?$/, '.d.ts'),
    )
  }
  return { types, sources, sourcePaths }
}

const ONE_APP_TYPES_CACHE_NAME = 'one-app-types-v1'
const ONE_APP_TYPES_OUT_ROOT = join(
  homedir(),
  '.cache/contrast-tasks',
  `${ONE_APP_TYPES_CACHE_NAME}-out`,
)
const ONE_APP_TYPES_MAX_OUT = 8

type CachedOneAppTypesPayload = {
  outName: string
  files: string[]
  inputs: string[]
}

function isCachedOneAppTypesPayload(value: unknown): value is CachedOneAppTypesPayload {
  if (!value || typeof value !== 'object') return false
  const outName = Reflect.get(value, 'outName')
  const files = Reflect.get(value, 'files')
  const inputs = Reflect.get(value, 'inputs')
  return (
    typeof outName === 'string' &&
    /^[a-z0-9-]+$/.test(outName) &&
    Array.isArray(files) &&
    files.every((item) => typeof item === 'string') &&
    Array.isArray(inputs) &&
    inputs.every((item) => typeof item === 'string')
  )
}

function pruneOldOneAppTypeCaches() {
  if (!existsSync(ONE_APP_TYPES_OUT_ROOT)) return
  const entries = readdirSync(ONE_APP_TYPES_OUT_ROOT)
    .filter((name) => !name.includes('.'))
    .map((name) => {
      const full = join(ONE_APP_TYPES_OUT_ROOT, name)
      try {
        return { full, mtimeMs: statSync(full).mtimeMs }
      } catch {
        return null
      }
    })
    .filter((entry): entry is { full: string; mtimeMs: number } => entry !== null)
    .sort((left, right) => right.mtimeMs - left.mtimeMs)
  for (const stale of entries.slice(ONE_APP_TYPES_MAX_OUT)) {
    rmSync(stale.full, { recursive: true, force: true })
  }
}

// emits the declarations and tsconfigs an installed package resolves from this folder alone
export async function emitOneAppTypes(output: string) {
  const { types, sources, sourcePaths } = oneTypeExports()
  const csstypeSource = await realpath(join(repo, 'node_modules/csstype'))
  const reactSource = await realpath(join(repo, 'node_modules/@types/react'))
  const depVersion = (dir: string) => {
    try {
      const pkg: unknown = JSON.parse(readFileSync(join(dir, 'package.json'), 'utf8'))
      return pkg && typeof pkg === 'object'
        ? String(Reflect.get(pkg, 'version') ?? '')
        : ''
    } catch {
      return ''
    }
  }
  const stampOptions = !hostCheckCacheDisabled()
    ? {
        cacheName: ONE_APP_TYPES_CACHE_NAME,
        repoRoot: repo,
        scanPaths: [
          'packages/one-v3/package.json',
          'packages/one-v3/tsconfig',
          'tsconfig.json',
          'scripts/ops/one-v3-release/emit-app-types.ts',
          'scripts/lib/emit-repo-declaration-graph.ts',
        ],
        salt: JSON.stringify({
          sources: [...sources].sort(),
          csstype: depVersion(csstypeSource),
          react: depVersion(reactSource),
        }),
      }
    : null
  if (stampOptions) {
    const hit = tryHitRecordedHostCheck(stampOptions)
    if (hit && isCachedOneAppTypesPayload(hit.payload)) {
      const cachedDir = join(ONE_APP_TYPES_OUT_ROOT, hit.payload.outName)
      if (existsSync(join(cachedDir, '.ready'))) {
        rmSync(output, { recursive: true, force: true })
        mkdirSync(output, { recursive: true })
        cpSync(join(cachedDir, 'files'), output, { recursive: true })
        return {
          emitted: {
            files: hit.payload.files.map((file) => join(output, file)),
            inputs: hit.payload.inputs.map((file) => join(repo, file)),
          },
          types,
        }
      }
    }
  }
  const emitted = await emitRepoDeclarationGraph({
    repository: repo,
    output,
    roots: [
      ...new Set([...roots, ...[...sources].map((entry) => join(frameworkPath, entry))]),
    ],
    globalDeclarations: new Set([universal, jsx]),
    outputPath: packedPath,
    relocateReference(file, specifier, resolved) {
      if (resolved && packsDeclaration(resolved)) return
      // bare, so the app's own React types and One's resolve to one copy: the packed
      // tsconfig maps react to the bundled copy, and an app that sets its own paths
      // resolves both through node_modules
      if (specifier === 'react' || specifier.startsWith('react/')) return
      if (isBuiltin(specifier) || externalTypePackages.has(specifier.split('/')[0]))
        return
      throw new Error(`${file}: cannot pack declaration reference ${specifier}`)
    },
    compilerOptions: (options) => ({
      ...options,
      lib: ['lib.esnext.d.ts', 'lib.dom.d.ts', 'lib.dom.iterable.d.ts'],
      paths: {
        ...options.paths,
        ...Object.fromEntries(
          [...sourcePaths].map(([specifier, file]) => [specifier, [file]]),
        ),
        '@peach/globals': [join(repo, 'packages/peach-globals/src/index.ts')],
        'peach-engine/*': [join(repo, 'packages/peach-engine/*')],
      },
    }),
  })
  for (const [source, destination] of [
    [csstypeSource, 'csstype'],
    [reactSource, 'react'],
  ]) {
    const target = join(output, destination)
    await cp(source, target, {
      recursive: true,
      filter: (path) =>
        !isNestedModule(source, path) && !/\.(?:js|mjs|cjs|map)$/.test(path),
    })
  }
  // keep release declarations usable even when a file: install drops nested node_modules
  for (const file of ['react/index.d.ts', 'react/ts5.0/index.d.ts']) {
    const path = join(output, file)
    const source = await Bun.file(path).text()
    await writeFile(
      path,
      source.replace('from "csstype"', `from "${csstypeImport(path, output)}"`),
    )
  }
  await cp(join(frameworkDir, 'tsconfig'), join(output, 'tsconfig'), { recursive: true })
  const tsconfig = async (
    file: string,
    environment: 'web' | 'universal',
    edit: (options: object) => object = (options) => options,
  ) => {
    const path = join(output, 'tsconfig', file)
    const { compilerOptions, ...config } = await Bun.file(path).json()
    await writeFile(
      path,
      JSON.stringify(
        {
          ...config,
          files: [`../${packedFramework}/env/${environment}.d.ts`],
          include: config.include ?? ['${configDir}/**/*'],
          compilerOptions: { ...edit(compilerOptions), types: [] },
        },
        null,
        2,
      ) + '\n',
    )
  }
  await tsconfig('web.json', 'web')
  await tsconfig('app.json', 'universal', (options) => ({
    ...options,
    paths: {
      ...('paths' in options && typeof options.paths === 'object' ? options.paths : {}),
      ...Object.fromEntries(
        [...types].map(([name, file]) => ['one' + name.slice(1), ['../' + file]]),
      ),
      react: ['../react/index.d.ts'],
      'react/*': ['../react/*'],
      csstype: ['../csstype/index.d.ts'],
    },
  }))
  if (stampOptions) {
    const outName = `t-${randomUUID().replaceAll('-', '').slice(0, 16)}`
    const stage = join(ONE_APP_TYPES_OUT_ROOT, `${outName}.${process.pid}.tmp`)
    const dest = join(ONE_APP_TYPES_OUT_ROOT, outName)
    try {
      mkdirSync(ONE_APP_TYPES_OUT_ROOT, { recursive: true })
      mkdirSync(stage, { recursive: true })
      cpSync(output, join(stage, 'files'), { recursive: true })
      writeFileSync(join(stage, '.ready'), '1\n')
      renameSync(stage, dest)
      const tsconfigFiles = readdirSync(join(frameworkDir, 'tsconfig')).map((name) =>
        join('packages/one-v3/tsconfig', name),
      )
      writeRecordedHostCheck(stampOptions, {
        files: [
          ...emitted.inputs,
          'packages/one-v3/package.json',
          'tsconfig.json',
          'scripts/ops/one-v3-release/emit-app-types.ts',
          'scripts/lib/emit-repo-declaration-graph.ts',
          ...tsconfigFiles,
        ],
        payload: {
          outName,
          files: emitted.files.map((file) => relative(output, file)),
          inputs: emitted.inputs.map((file) => relative(repo, file)),
        } satisfies CachedOneAppTypesPayload,
      })
      pruneOldOneAppTypeCaches()
    } catch {
      rmSync(stage, { recursive: true, force: true })
    }
  }
  return { emitted, types }
}

if (import.meta.main)
  await emitOneAppTypes(resolve(process.argv[2] ?? join(frameworkDir, 'dist-types')))
