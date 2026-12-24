import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  lstatSync,
  readFileSync,
  renameSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { basename, dirname, isAbsolute, join, resolve } from 'node:path'
import { z } from 'zod'

export { trackedInputs }

const onePlatformRoot = 'packages/one-v3/src/platform'
const frameworkInputs = [
  'bun.lock',
  'package.json',
  'bunfig.toml',
  'patches',
  'packages/peach-engine/native',
  'packages/peach-engine/skia',
  'packages/peach-engine/scripts/canvaskit-aot-contract.ts',
  'packages/peach-engine/scripts/canvaskit-build-contract.ts',
  'packages/peach-engine/scripts/canvaskit-build-utils.ts',
  'packages/peach-engine/scripts/canvaskit-manifest.ts',
  'packages/peach-engine/scripts/canvaskit-text-data.ts',
  'packages/peach-engine/core-abi',
  'packages/peach-globals/build',
  'packages/peach-preview/framework',
  'packages/peach-preview/ios/PeachSystemFonts.mm',
  'packages/peach-preview/package.json',
  'packages/one-bundler/src/nativeSourceContract.ts',
  'packages/one-v3/native',
  'packages/one-bundler/vendor',
  'packages/one-native-engine/src/bunEngine.ts',
  'packages/one-native-engine/src/nitroInputs.ts',
  'packages/one-v3/src/build/ios/ios-app-image.swift',
  'packages/one-v3/src/build/ios/iosAppShell.ts',
]
const appInputs = [
  'bun.lock',
  'package.json',
  'bunfig.toml',
  'patches',
  'app.config.ts',
  'one.config.ts',
  'modules',
  'native',
  'vendor',
  'scripts/ios-v3.ts',
  'scripts/ios-v3-swift-packages.ts',
  'scripts/ios-v3-packages',
  ':(glob)**/*.swift',
  ':(glob)**/*.d.swift.ts',
  ':(glob)**/*.h',
  ':(glob)**/*.m',
  ':(glob)**/*.mm',
  ':(glob)**/*.c',
  ':(glob)**/*.cpp',
]

function hashDiskEntry(absPath: string, algorithm: string) {
  const stat = lstatSync(absPath, { throwIfNoEntry: false })
  if (!stat) return null
  if (!stat.isFile()) return
  const bytes = readFileSync(absPath)
  const hash = createHash(algorithm)
    .update(`blob ${bytes.length}\0`)
    .update(bytes)
    .digest('hex')
  const mode = stat.mode & 0o100 ? '100755' : '100644'
  return `${mode} ${hash} 0`
}

// a commit keys its tree; without one the key covers the checkout, edits included
function trackedInputs(
  root: string,
  paths: string[],
  include = (_: string) => true,
  commit?: string,
) {
  const git = (args: string[]) => {
    const result = spawnSync('git', args, {
      cwd: root,
      encoding: 'utf8',
      maxBuffer: 64 * 1024 * 1024,
      windowsHide: true,
    })
    return result.status === 0 ? result.stdout : null
  }
  if (commit) {
    const tree = git(['ls-tree', '-r', '-z', '--full-tree', commit, '--', ...paths])
    if (tree === null) return
    const entries: string[] = []
    for (const entry of tree.split('\0')) {
      if (!entry) continue
      const tab = entry.indexOf('\t')
      const path = entry.slice(tab + 1)
      if (!include(path)) continue
      const [mode, type, object] = entry.slice(0, tab).split(' ')
      if (type !== 'blob' || (mode !== '100644' && mode !== '100755')) return
      entries.push(`${mode} ${object} 0\t${path}\0`)
    }
    return keyEntries(entries)
  }
  const staged = git(['ls-files', '--stage', '-z', '--', ...paths])
  if (staged === null) return
  const diff = git([
    'diff',
    '--no-ext-diff',
    '--no-textconv',
    '--no-renames',
    '--name-only',
    '--relative',
    '-z',
    '--',
    ...paths,
  ])
  if (diff === null) return
  const untracked = git([
    'ls-files',
    '--others',
    '--exclude-standard',
    '-z',
    '--',
    ...paths,
  ])
  if (untracked === null) return

  const algorithm = git(['rev-parse', '--show-object-format'])?.trim()
  if (!algorithm) return
  const entries = new Map<string, string>()
  for (const entry of staged.split('\0')) {
    if (!entry) continue
    const tab = entry.indexOf('\t')
    const path = entry.slice(tab + 1)
    if (!include(path)) continue
    const metadata = entry.slice(0, tab)
    // a symlink or submodule does not identify the bytes read by the build.
    if (!/^100(?:644|755) [a-f0-9]+ 0$/.test(metadata)) return
    entries.set(path, metadata)
  }
  for (const rel of new Set([...diff.split('\0'), ...untracked.split('\0')])) {
    if (!rel || !include(rel)) continue
    const state = hashDiskEntry(join(root, rel), algorithm)
    if (state === undefined) return
    if (state === null) entries.delete(rel)
    else entries.set(rel, state)
  }
  return keyEntries(
    [...entries.keys()].sort().map((rel) => `${entries.get(rel)}\t${rel}\0`),
  )
}

function keyEntries(entries: readonly string[]) {
  const hash = createHash('sha256')
  for (const entry of entries) hash.update(entry)
  return hash.digest('hex')
}

// the native inputs of an app-independent One runtime, the framework half of the app key
const NON_IOS_RUNTIME_PREFIXES = [
  'packages/peach-engine/skia/modules/canvaskit/',
  'packages/peach-engine/native/canvaskit/',
  'packages/peach-engine/core-abi/gpu/web/',
  'packages/peach-engine/core-abi/web/',
  'packages/peach-engine/core-abi/android/',
  'packages/peach-engine/core-abi/linux/',
  'packages/peach-engine/core-abi/windows/',
]

function iosFrameworkSourceKey(
  framework: string,
  platformInputs: readonly string[],
  commit?: string,
) {
  return trackedInputs(
    framework,
    [...frameworkInputs, ...platformInputs],
    (path) =>
      !path.endsWith('.md') &&
      !NON_IOS_RUNTIME_PREFIXES.some((prefix) => path.startsWith(prefix)),
    commit,
  )
}

export const ONE_RUNTIME_INPUT_PATHS = [...frameworkInputs, onePlatformRoot] as const

export function oneRuntimeSourceKey(framework: string, commit?: string) {
  return iosFrameworkSourceKey(framework, [onePlatformRoot], commit)
}

// the Android runtime compiles the same framework inputs, its own host and no Apple host
const NON_ANDROID_RUNTIME_PREFIXES = [
  'packages/peach-preview/ios/',
  ...NON_IOS_RUNTIME_PREFIXES.filter((prefix) => !prefix.endsWith('/android/')),
  'packages/peach-engine/core-abi/apple/',
  'packages/peach-engine/core-abi/ios/',
  'packages/peach-engine/core-abi/macos/',
]

export function oneAndroidRuntimeSourceKey(framework: string, commit?: string) {
  return trackedInputs(
    framework,
    [...frameworkInputs, onePlatformRoot],
    (path) =>
      !path.endsWith('.md') &&
      !NON_ANDROID_RUNTIME_PREFIXES.some((prefix) => path.startsWith(prefix)),
    commit,
  )
}

// the Linux runtime also carries the host script and links against its build image
const NON_LINUX_RUNTIME_PREFIXES = [
  'packages/peach-preview/ios/',
  ...NON_IOS_RUNTIME_PREFIXES.filter((prefix) => !prefix.endsWith('/linux/')),
  'packages/peach-engine/core-abi/apple/',
  'packages/peach-engine/core-abi/ios/',
  'packages/peach-engine/core-abi/macos/',
]

export function oneLinuxRuntimeSourceKey(framework: string) {
  return trackedInputs(
    framework,
    [
      ...frameworkInputs,
      onePlatformRoot,
      'packages/one-runtime/src',
      'scripts/ops/one-v3-release/linux-host.Dockerfile',
    ],
    (path) =>
      !path.endsWith('.md') &&
      !NON_LINUX_RUNTIME_PREFIXES.some((prefix) => path.startsWith(prefix)),
  )
}

// compute both Apple and Android runtime keys from one `git ls-tree` walk.
export function oneRuntimeSourceKeys(framework: string, commit: string) {
  const result = spawnSync(
    'git',
    ['ls-tree', '-r', '-z', '--full-tree', commit, '--', ...ONE_RUNTIME_INPUT_PATHS],
    { cwd: framework, encoding: 'utf8', maxBuffer: 64 * 1024 * 1024, windowsHide: true },
  )
  if (result.status !== 0) return
  const appleEntries: string[] = []
  const androidEntries: string[] = []
  for (const entry of result.stdout.split('\0')) {
    if (!entry) continue
    const tab = entry.indexOf('\t')
    const path = entry.slice(tab + 1)
    if (path.endsWith('.md')) continue
    const includeApple = !NON_IOS_RUNTIME_PREFIXES.some((prefix) =>
      path.startsWith(prefix),
    )
    const includeAndroid = !NON_ANDROID_RUNTIME_PREFIXES.some((prefix) =>
      path.startsWith(prefix),
    )
    if (!includeApple && !includeAndroid) continue
    const [mode, type, object] = entry.slice(0, tab).split(' ')
    if (type !== 'blob' || (mode !== '100644' && mode !== '100755')) return
    const record = `${mode} ${object} 0\t${path}\0`
    if (includeApple) appleEntries.push(record)
    if (includeAndroid) androidEntries.push(record)
  }
  return { apple: keyEntries(appleEntries), android: keyEntries(androidEntries) }
}

export function iosNativeSourceKey(
  framework: string,
  app: string,
  platformInputs: readonly string[] = [onePlatformRoot],
) {
  const frameworkFiles = iosFrameworkSourceKey(framework, platformInputs)
  const appFiles = trackedInputs(app, appInputs)
  if (!frameworkFiles || !appFiles) return
  return createHash('sha256').update(frameworkFiles).update(appFiles).digest('hex')
}

// the Wasm compiles the engine's and core-abi's native sources and runs only the TypeScript
// its build scripts import or bundle; the rest of their TypeScript is runtime JavaScript
export function coreWasmSourceKey(framework: string) {
  const core = 'packages/peach-engine/core-abi'
  const platform = /^(android|apple|ios|linux|macos|windows)\//
  const script = /\.(?:ts|tsx|mts|mjs)$/
  const ts = new Bun.Transpiler({ loader: 'ts' })
  const tsx = new Bun.Transpiler({ loader: 'tsx' })
  const build = new Set<string>()
  const visit = (file: string) => {
    if (build.has(file)) return
    build.add(file)
    const scanner = file.endsWith('x') ? tsx : ts
    for (const { path } of scanner.scanImports(readFileSync(file, 'utf8'))) {
      if (!path.startsWith('.')) continue
      const base = resolve(dirname(file), path)
      const found = [base, base + '.ts', base + '.tsx', join(base, 'index.ts')].find(
        (candidate) =>
          script.test(candidate) && existsSync(candidate) && statSync(candidate).isFile(),
      )
      if (found) visit(found)
    }
  }
  for (const entry of [
    'closure/build.ts',
    'closure/prepare-native.ts',
    'markdown/build.ts',
    'ios/entry.ts',
    'ios/globals.ts',
  ])
    visit(resolve(framework, core, entry))
  return trackedInputs(framework, [core, 'packages/peach-engine/native'], (path) => {
    if (path.endsWith('.md')) return false
    if (path.startsWith(core) && platform.test(path.slice(core.length + 1))) return false
    return !script.test(path) || build.has(resolve(framework, path))
  })
}

const linkReceipt = z.object({
  key: z.string(),
  inputs: z.array(z.string()),
  resources: z.array(z.string()),
  guestFramework: z.string().optional(),
  deferredFrameworks: z.array(z.string()).optional(),
  files: z.string(),
})
type NativeLink = Pick<
  z.infer<typeof linkReceipt>,
  'inputs' | 'resources' | 'guestFramework' | 'deferredFrameworks'
>

function fileState(files: readonly string[]) {
  const stats = files.map((path) => statSync(path, { throwIfNoEntry: false }))
  if (stats.some((stat) => !stat)) return
  return JSON.stringify(stats.map((stat) => [stat?.size, stat?.mtimeMs]))
}

function nativeKey(sources: string, config: unknown, files: string[]) {
  return createHash('sha256')
    .update(sources)
    .update(JSON.stringify(config))
    .update(fileState(files) ?? '')
    .digest('hex')
}

// a development host carries no app code, so the native inputs that key a link and
// the dev server it loads from identify the whole app: an unchanged one is reused
export function iosDevHostReceipt(
  output: string,
  bundle: string,
  config: unknown,
  files: string[],
  sources: () => string | undefined,
) {
  const marker = join(output, 'dev-host.json')
  const executable = join(bundle, 'PeachCoreHost')
  const key = () => {
    const current = sources()
    return current && nativeKey(current, config, files)
  }
  return {
    current() {
      if (!statSync(marker, { throwIfNoEntry: false })) return false
      const receipt = devHostReceipt.parse(JSON.parse(readFileSync(marker, 'utf8')))
      return receipt.key === key() && fileState([executable]) === receipt.files
    },
    write() {
      const current = key()
      const files = fileState([executable])
      if (!current || !files) return
      writeFileSync(marker + '.new', JSON.stringify({ key: current, files }))
      renameSync(marker + '.new', marker)
    },
  }
}
const devHostReceipt = z.object({ key: z.string(), files: z.string() })

export function iosNativeLinkCache(
  output: string,
  sources: string,
  config: unknown,
  files: string[],
  bundleFiles: readonly string[],
) {
  const marker = join(output, 'native-link.json')
  const key = nativeKey(sources, config, files)
  const linkFiles = (link: NativeLink) => [
    ...link.inputs.flatMap((input) => {
      if (isAbsolute(input)) return [input]
      const orderFile = '-Wl,-order_file,'
      return input.startsWith(orderFile) ? [input.slice(orderFile.length)] : []
    }),
    ...link.resources,
    ...(link.guestFramework ? [link.guestFramework] : []),
    ...(link.deferredFrameworks ?? []).flatMap((framework) => [
      join(framework, 'Info.plist'),
      join(framework, basename(framework, '.framework')),
    ]),
    ...bundleFiles,
  ]
  return {
    read() {
      if (!statSync(marker, { throwIfNoEntry: false })) return
      const receipt = linkReceipt.parse(JSON.parse(readFileSync(marker, 'utf8')))
      if (receipt.key === key && fileState(linkFiles(receipt)) === receipt.files)
        return receipt
    },
    write(link: NativeLink) {
      const paths = linkFiles(link)
      const files = fileState(paths)
      if (!files) {
        console.log(
          `iOS native link receipt skipped; missing ${paths.filter((path) => !statSync(path, { throwIfNoEntry: false })).join(', ')}`,
        )
        return
      }
      writeFileSync(marker + '.new', JSON.stringify({ ...link, key, files }))
      renameSync(marker + '.new', marker)
    },
  }
}
