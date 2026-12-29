import {
  cpSync,
  existsSync,
  mkdirSync,
  readFileSync,
  realpathSync,
  statSync,
  utimesSync,
  writeFileSync,
} from 'node:fs'
import { mkdtemp } from 'node:fs/promises'
import { homedir } from 'node:os'
import { dirname, join, relative, resolve } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { bunExecutable, bunEnvironment } from '@one/bundler/bun-process'
import {
  removeRetrying,
  removeRetryingSync,
  renameRetrying,
} from '@one/bundler/host-files'
import { findProjectModule } from '@one/bundler/module-resolver'
import { stageRuntimeFiles } from '@one/bundler/web-stage'
import {
  downloadVerifiedFile,
  hasVerifiedFile,
  nativeReleaseOrigin,
  withRuntimeInstallLock,
} from './verifiedDownload'
import type { NativeDevTarget } from './devTarget'

// the native compiler and runtimes carry the engine, so they never ship on npm: the
// release uploads them beside the CLI downloads as archives/<sha256>.tgz under a
// pins/<source commit>.json, and an installed framework fetches the ones its commit pins
export const nativeCompilerPackage = '@one/native-compiler'
export const headlessRuntimeArchivePrefix = 'one-headless-runtime-'
export const stageRuntimeArchivePrefix = 'one-stage-runtime-'

export function oneRuntimePackageName(slice: string, reactNative = false) {
  return `@one/runtime-${slice}${reactNative ? '-react-native' : ''}`
}

export function nativeArchiveStem(name: string) {
  return name.replace(/^@/, '').replace('/', '-')
}

// the plain slice's name also prefixes the react-native slice
export function isNativePackageArchive(file: string, name: string) {
  const prefix = nativeArchiveStem(name) + '-'
  return file.startsWith(prefix) && /^\d/.test(file.slice(prefix.length))
}

export const nativeTargetSlices = {
  ios: 'iphoneos-arm64',
  'ios-simulator': 'iphonesimulator-arm64',
  macos: 'macosx-arm64',
  android: 'android-arm64',
  'android-x86_64': 'android-x86_64',
  // a Linux app builds on, and for, the host's own architecture
  linux: 'linux-' + process.arch,
  windows: 'windows-x64',
}

type NativeBuildTarget = keyof typeof nativeTargetSlices
export const nativeTargetNames = {
  ios: 'iOS',
  'ios-simulator': 'iOS Simulator',
  macos: 'macOS',
  android: 'Android',
  'android-x86_64': 'Android x86_64',
  linux: 'Linux',
  windows: 'Windows',
} satisfies Record<NativeBuildTarget, string>

export function isNativeBuildTarget(
  target: string | undefined,
): target is NativeBuildTarget {
  return target !== undefined && Object.hasOwn(nativeTargetSlices, target)
}

interface PinnedArchive {
  name: string
  size: number
  sha256: string
}

function pinnedArchives(value: unknown, commit: string): PinnedArchive[] {
  if (
    typeof value === 'object' &&
    value !== null &&
    'sourceCommit' in value &&
    value.sourceCommit === commit &&
    'artifacts' in value &&
    Array.isArray(value.artifacts)
  )
    return value.artifacts.map((artifact: unknown) => {
      if (
        typeof artifact === 'object' &&
        artifact !== null &&
        'name' in artifact &&
        typeof artifact.name === 'string' &&
        'size' in artifact &&
        typeof artifact.size === 'number' &&
        Number.isSafeInteger(artifact.size) &&
        artifact.size > 0 &&
        'sha256' in artifact &&
        typeof artifact.sha256 === 'string' &&
        /^[0-9a-f]{64}$/.test(artifact.sha256)
      )
        return { name: artifact.name, size: artifact.size, sha256: artifact.sha256 }
      throw new Error('The One build support download is invalid')
    })
  throw new Error('The One build support download is invalid')
}

function releaseLocation(releaseRoot: URL) {
  const release: unknown = JSON.parse(
    readFileSync(new URL('native-release.json', releaseRoot), 'utf8'),
  )
  if (
    typeof release !== 'object' ||
    release === null ||
    !('sourceCommit' in release) ||
    typeof release.sourceCommit !== 'string' ||
    !/^[0-9a-f]{40}$/.test(release.sourceCommit)
  )
    throw new Error('This One release has no downloadable build support')
  const cache = join(process.env.ONE_HOME || join(homedir(), '.one'), 'native')
  return { commit: release.sourceCommit, cache, origin: nativeReleaseOrigin() }
}

// a release adds windows after its other platforms, so windows reads a pin of its own
export async function releaseArchives(commit: string, origin: string) {
  const pin = process.platform === 'win32' ? commit + '-windows-x64' : commit
  const response = await fetch(`${origin}/pins/${pin}.json`, {
    signal: AbortSignal.timeout(10_000),
  })
  if (!response.ok)
    throw new Error(
      `The One build support download is unavailable (HTTP ${response.status})`,
    )
  return pinnedArchives(await response.json(), commit)
}

const unusedReleaseMs = 30 * 24 * 60 * 60_000

function markUsed(path: string) {
  const now = new Date()
  if (existsSync(path)) utimesSync(path, now, now)
}

// every one version pins its own archives and installs, so an upgrade would leave
// the last one behind for good
function removeUnusedReleases(cache: string) {
  for (const kept of ['*.tgz', '{installed,headless,stage}/*'])
    for (const path of new Bun.Glob(kept).scanSync({
      cwd: cache,
      absolute: true,
      onlyFiles: false,
    }))
      if (
        !path.endsWith('.lock') &&
        Date.now() - statSync(path).mtimeMs > unusedReleaseMs
      )
        removeRetryingSync(path, { recursive: true, force: true })
}

async function downloadReleaseArchives(
  archives: readonly PinnedArchive[],
  cache: string,
  origin: string,
  label: string,
) {
  const files = archives.map(({ size, sha256 }) => ({
    size,
    sha256,
    destPath: join(cache, sha256 + '.tgz'),
    url: `${origin}/archives/${sha256}.tgz`,
    label,
  }))
  const pending = (
    await Promise.all(
      files.map(async (file) =>
        (await hasVerifiedFile(file.destPath, file.sha256)) ? undefined : file,
      ),
    )
  ).filter((file) => file !== undefined)
  if (pending.length) {
    const bytes = pending.reduce((size, file) => size + file.size, 0)
    console.error(
      `Downloading ${label} (${(bytes / 1_000_000).toFixed(1)} MB) to ${cache}`,
    )
    // keep the install lock until every archive has been cached or cleaned up
    for (const result of await Promise.allSettled(pending.map(downloadVerifiedFile))) {
      if (result.status === 'rejected') throw result.reason
    }
  }
  for (const { destPath } of files) markUsed(destPath)
  if (pending.length) removeUnusedReleases(cache)
  return files.map(({ destPath }) => destPath)
}

// a complete local set can come from an offline store. managed installs live
// together under the release commit so upgrading the CLI selects the new set.
export async function installNativeRelease(
  root: string,
  releaseRoot: URL,
  packages: readonly string[],
  label = 'native build support',
): Promise<string> {
  if (
    packages.every((name) => existsSync(join(root, 'node_modules', name, 'package.json')))
  )
    return root
  const { commit, cache, origin } = releaseLocation(releaseRoot)
  const installRoot = join(cache, 'installed', commit)
  const marker = (name: string) =>
    join(installRoot, 'node_modules', name, '.one-installed')
  return withRuntimeInstallLock(installRoot, async () => {
    markUsed(installRoot)
    const missing = packages.filter((name) => !existsSync(marker(name)))
    if (!missing.length) return installRoot
    const archives = await releaseArchives(commit, origin)
    const selected = missing.map((name) => {
      const archive = archives.find((entry) => isNativePackageArchive(entry.name, name))
      if (!archive) throw new Error(`This One release has no ${label}`)
      return archive
    })
    const files = await downloadReleaseArchives(selected, cache, origin, label)
    mkdirSync(installRoot, { recursive: true })
    if (!existsSync(join(installRoot, 'package.json')))
      writeFileSync(join(installRoot, 'package.json'), '{"private":true}\n')
    const failure = `Could not prepare ${label}`
    try {
      runNativeProgram(
        installRoot,
        ['add', '--no-save', '--silent', ...files.map((file) => 'file:' + file)],
        failure,
      )
    } catch (cause) {
      throw new Error(failure, { cause })
    }
    const bundledModules = fileURLToPath(new URL('dist-lib/node_modules', releaseRoot))
    for (const peer of ['react', 'react-dom', 'scheduler']) {
      const src = join(bundledModules, peer)
      const dest = join(installRoot, 'node_modules', peer)
      if (existsSync(src) && !existsSync(dest)) cpSync(src, dest, { recursive: true })
    }
    for (const name of missing) writeFileSync(marker(name), '')
    return installRoot
  })
}

export async function installWebRuntime(releaseRoot: URL, kind: 'headless' | 'stage') {
  const label = kind === 'stage' ? 'Stage build support' : 'headless test support'
  const prefix =
    kind === 'stage' ? stageRuntimeArchivePrefix : headlessRuntimeArchivePrefix
  const { commit, cache, origin } = releaseLocation(releaseRoot)
  const runtime = join(cache, kind, commit)
  return withRuntimeInstallLock(runtime, async () => {
    if (existsSync(runtime)) {
      markUsed(runtime)
      return runtime
    }
    const archive = (await releaseArchives(commit, origin)).find(({ name }) =>
      name.startsWith(prefix),
    )
    if (!archive) throw new Error(`This One release has no ${label}`)
    const [file] = await downloadReleaseArchives([archive], cache, origin, label)
    const staging = await mkdtemp(runtime + '-')
    try {
      await new Bun.Archive(Bun.gunzipSync(await Bun.file(file).bytes())).extract(staging)
      const files =
        kind === 'stage' ? stageRuntimeFiles : ['abi.wasm', 'font.ttf', 'headless.cjs']
      if (files.some((name) => !existsSync(join(staging, name))))
        throw new Error(`The One ${label} is incomplete`)
      await renameRetrying(staging, runtime)
      return runtime
    } finally {
      await removeRetrying(staging, { recursive: true, force: true })
    }
  })
}

// the first import of one.config.ts fixes its values for the rest of the process
export function setNativeBuildEnvironment(target: NativeBuildTarget) {
  const platform =
    target === 'android-x86_64' ? 'android' : target === 'ios-simulator' ? 'ios' : target
  process.env.NODE_ENV = 'production'
  process.env.ONE_PLATFORM = platform
  return platform
}

export async function nativeBuildPackages(
  root: string,
  releaseRoot: URL | undefined,
  target: NativeBuildTarget,
  runtime?: string,
) {
  const platform = setNativeBuildEnvironment(target)
  return nativeToolPackages(
    root,
    releaseRoot,
    platform === 'ios' || platform === 'macos' ? 'apple' : platform,
    nativeTargetNames[target] + ' build support',
    target,
    runtime,
  )
}

export async function nativeDevPackages(
  root: string,
  releaseRoot: URL,
  target?: NativeDevTarget | 'windows',
  reactNative = false,
) {
  return nativeToolPackages(
    root,
    releaseRoot,
    'dev',
    'native development support',
    target,
    undefined,
    reactNative,
  )
}

// a react native app downloads the react native runtime slice for its target
// instead of the plain one; every other app never fetches it
async function runtimePackageFor(
  root: string,
  target: NativeBuildTarget,
  reactNative?: boolean,
) {
  const slice = nativeTargetSlices[target]
  if (target === 'macos' || target === 'linux' || target === 'windows')
    return oneRuntimePackageName(slice)
  if (reactNative === undefined) {
    const { loadOneOptions } = await import('@one/bundler/project-options')
    const { native } = await loadOneOptions(root)
    reactNative = native !== false && native.reactNative
  }
  return oneRuntimePackageName(slice, reactNative)
}

function runtimeDirectory(root: string, name: string, label: string) {
  const manifest = findProjectModule(root, name + '/runtime.json')
  if (!manifest) throw new Error(`This One release is missing ${label} (${name})`)
  return dirname(manifest)
}

export async function installedRuntimeDirectory(
  root: string,
  target: NativeBuildTarget,
  runtime?: string,
) {
  setNativeBuildEnvironment(target)
  if (runtime) return resolve(runtime)
  return runtimeDirectory(
    root,
    await runtimePackageFor(root, target),
    nativeTargetNames[target] + ' runtime',
  )
}

async function nativeToolPackages(
  root: string,
  releaseRoot: URL | undefined,
  platform: string,
  label: string,
  target?: NativeBuildTarget,
  runtime?: string,
  reactNative?: boolean,
) {
  const runtimePackage =
    !runtime &&
    target &&
    releaseRoot &&
    (await runtimePackageFor(root, target, reactNative))
  const packageRoot = releaseRoot
    ? await installNativeRelease(
        root,
        releaseRoot,
        [nativeCompilerPackage, ...(runtimePackage ? [runtimePackage] : [])],
        label,
      )
    : root
  const entry = nativeToolEntry(packageRoot, platform, label)
  if (runtimePackage) runtime = runtimeDirectory(packageRoot, runtimePackage, label)
  return { entry, runtime, dependencyRoot: packageRoot }
}

export function nativeToolEntry(packageRoot: string, platform: string, label: string) {
  const entry = findProjectModule(packageRoot, nativeCompilerPackage + '/' + platform)
  if (!entry) throw new Error(`This One release is missing ${label}`)
  return entry
}

export function runNativeProgram(root: string, args: string[], failure: string) {
  const result = Bun.spawnSync([bunExecutable, ...args], {
    cwd: root,
    env: bunEnvironment(),
    stdout: 'pipe',
    stderr: 'pipe',
    windowsHide: true,
  })
  const output = result.stdout.toString().trimEnd()
  if (!result.success) {
    const stderr = result.stderr.toString()
    const lines = [...stderr.split(/\r?\n/), ...output.split(/\r?\n/)]
    // a failed command or a tool's exit code only wraps the output that explains it
    const wrapper = (line: string) =>
      /^(?:error|Error): (?:Command failed:|.* exited (?:\d+|null)$)/.test(line)
    const diagnostic =
      lines.find(
        (line) =>
          !wrapper(line) &&
          /^(?:error: |.+:\d+: error: |.+: (?:fatal )?error [A-Z]+\d+: )/.test(line),
      ) ??
      lines.find(
        (line) =>
          !wrapper(line) && /^(?:[A-Z][A-Za-z0-9_]*Error|E[A-Z]{2,}): /.test(line),
      )
    if (diagnostic) {
      // the message's own indented lines follow it, up to the stack
      const rest = lines.slice(lines.indexOf(diagnostic) + 1)
      const end = rest.findIndex((line) => !/^\s+(?!at )\S/.test(line))
      const message = [diagnostic, ...(end < 0 ? rest : rest.slice(0, end))].join('\n')
      throw new Error(message.trim().replace(/^error: /, ''))
    }

    const toolOutput = [stderr.trim(), output.trim()].filter(Boolean).join('\n')
    const summary = `${failure} (exit ${result.exitCode})`
    throw new Error(toolOutput ? `${summary}\n${toolOutput}` : summary)
  }
  return output
}

export function runNativeBuild(
  root: string,
  entry: string,
  target: NativeBuildTarget,
  args: string[],
) {
  // the compile is silent for many seconds, so say what is running
  console.error(`Building for ${nativeTargetNames[target]}`)
  const output = runNativeProgram(
    root,
    [entry, ...(target === 'windows' ? [] : [target]), ...args],
    `Build failed for ${target}`,
  )
  return builtAppPath(output, target)
}

function builtAppPath(output: string, target: NativeBuildTarget) {
  const app = output.split('\n').at(-1)
  if (!app) throw new Error(`The ${nativeTargetNames[target]} build returned no app path`)
  return app
}

export function runNativeDevBuild(
  root: string,
  target: NativeDevTarget,
  entry: string,
  runtime: string,
  output: string,
  url: URL,
) {
  const start = performance.now()
  const name = nativeTargetNames[target]
  console.error(`Building ${name} development app`)
  const build = runNativeProgram(
    root,
    [
      '--no-env-file',
      '--eval',
      `const [entry, root, target, runtime, output, url] = process.argv.slice(1);
const { installedAppleDevHost, installedAndroidDevHost } = await import(entry);
const host = target.startsWith('android') ? installedAndroidDevHost : installedAppleDevHost;
console.log(await host(root, target, runtime).build(output, new URL(url)));`,
      '--',
      pathToFileURL(entry).href,
      root,
      target,
      runtime,
      output,
      url.href,
    ],
    `Development build failed for ${name}`,
  )
  const app = builtAppPath(build, target)
  console.log(
    `Built ${name} development app · ${relative(realpathSync(root), app)} · ${Math.round(performance.now() - start)} ms`,
  )
  return app
}

export async function runNativeUpdatePublish(
  root: string,
  releaseRoot: URL | undefined,
  args: string[],
) {
  const label = 'update publishing support'
  const nativeRoot = releaseRoot
    ? await installNativeRelease(root, releaseRoot, [nativeCompilerPackage], label)
    : root
  const entry = nativeToolEntry(nativeRoot, 'apple', label)
  // start as bun so the installed compiler resolves its own dependencies
  const output = runNativeProgram(
    process.cwd(),
    [
      '--no-env-file',
      '--eval',
      `import { publishAppleUpdate } from ${JSON.stringify(pathToFileURL(entry).href)};
await publishAppleUpdate(process.argv.slice(1))`,
      '--',
      ...args,
    ],
    'update publishing failed',
  )
  if (output) console.log(output)
  return 0
}
