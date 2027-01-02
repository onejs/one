import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  lstatSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  readlinkSync,
  realpathSync,
  symlinkSync,
  unlinkSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { dirname, join, relative, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { posixSeparators } from '../../../one-bundler/src/hostPaths.ts'
import { nativeSkiaSourcesSha256 } from '../../scripts/canvaskit-manifest.ts'
import { androidBunNdk, androidNdkApi, androidSdk } from '../android/sdk.ts'

const here = dirname(fileURLToPath(import.meta.url))
const engine = resolve(here, '../..')
const homeBuilders = join(homedir(), 'builders')
// a per-login HOME links builders back to the account's tree; key archives on that real path
export const builderHome = dirname(
  existsSync(homeBuilders) ? realpathSync(homeBuilders) : homeBuilders,
)

export type NativeSkiaInputs = { source: string; libraries?: string }

export function nativeSkiaInputPrefixes({
  source,
  libraries,
}: NativeSkiaInputs): [string, string][] {
  const prefixes: [string, string][] = [[dirname(source), '<skia-source>']]
  if (libraries) prefixes.push([libraries, '<skia-libraries>'])
  return prefixes
}

const nativeSkiaLayouts = new Map<string, string>()

export function nativeSkiaLayoutKey(inputs: NativeSkiaInputs) {
  const { source, libraries } = inputs
  const key = `${source}\0${libraries ?? ''}`
  const cached = nativeSkiaLayouts.get(key)
  if (cached !== undefined) return cached
  const prefixes = nativeSkiaInputPrefixes(inputs)
  const normalize = (path: string) => {
    for (const [root, token] of prefixes) {
      if (path === root || path.startsWith(root + '/'))
        return token + path.slice(root.length)
    }
    return path
  }
  const hash = createHash('sha256')
  // a new include can change resolution without appearing in the old depfile.
  for (const root of libraries ? [source, libraries] : [source]) {
    const entries: string[] = []
    function visit(directory: string) {
      for (const entry of readdirSync(directory, { withFileTypes: true })) {
        if (entry.name === '__pycache__') continue
        const path = join(directory, entry.name)
        const name = relative(root, path)
        // preflight pins the external trees by DEPS. following their links
        // also hashes unrelated checkouts, git state and local tool caches.
        if (root === source && name === 'third_party/externals') {
          hash.update(readFileSync(join(source, 'DEPS')))
          continue
        }
        if (entry.isDirectory()) visit(path)
        else
          entries.push(
            entry.isSymbolicLink() ? name + ' -> ' + normalize(readlinkSync(path)) : name,
          )
      }
    }
    visit(root)
    hash.update(entries.sort().join('\0')).update('\0\0')
  }
  const layout = hash.digest('hex')
  nativeSkiaLayouts.set(key, layout)
  return layout
}

// preserve live links so concurrent checkouts do not clobber each other, and replace dangling links from removed trees.
// exclusive lock holders (prepare-native.ts) pass replaceSymlink to reclaim a live link from a prior aborted workspace.
export function ensureNativeIncludeLink(
  link: string,
  native: string,
  ownerError = 'native include owner differs',
  options?: { replaceSymlink?: boolean },
) {
  mkdirSync(dirname(link), { recursive: true })
  const entry = lstatSync(link, { throwIfNoEntry: false })
  if (entry) {
    if (existsSync(link)) {
      const directMatch = resolve(dirname(link), readlinkSync(link)) === resolve(native)
      const sameTarget =
        entry.isSymbolicLink() &&
        (directMatch ||
          (!options?.replaceSymlink &&
            existsSync(native) &&
            realpathSync(link) === realpathSync(native)))
      if (sameTarget) return
      if (!options?.replaceSymlink || !entry.isSymbolicLink()) throw new Error(ownerError)
      unlinkSync(link)
    } else {
      if (!entry.isSymbolicLink()) throw new Error(ownerError)
      unlinkSync(link)
    }
  }
  symlinkSync(native, link)
}

let skiaSources: string | undefined
export function nativeSkiaTree(target = 'host') {
  const hash = createHash('sha256').update(
    (skiaSources ??= nativeSkiaSourcesSha256(engine)),
  )
  const dawnPatch =
    target === 'ios' ||
    target === 'ios-simulator' ||
    (target === 'host' && process.platform === 'darwin')
      ? join(here, 'dawn-metal-libraries.patch')
      : target === 'host' && process.platform === 'linux'
        ? // dawn 77e3a0e4: vulkan surfaces honor their alpha mode. drop it once skia pins that
          join(here, 'dawn-vulkan-alpha.patch')
        : null
  if (dawnPatch) hash.update(readFileSync(dawnPatch))
  const key = hash.digest('hex').slice(0, 16)
  const root = join(builderHome, 'builders/canvaskit/closure-native/sources', key)
  return { key, root, skia: join(root, 'skia'), dawnPatch }
}

export function prepareNativeSkiaSource(source: ReturnType<typeof nativeSkiaTree>) {
  const prepared = spawnSync(
    'bash',
    [
      join(here, 'prepare-native-source.sh'),
      source.root,
      ...(source.dawnPatch ? [source.dawnPatch] : []),
    ],
    { stdio: 'inherit' },
  )
  if (prepared.error) throw prepared.error
  if (prepared.status !== 0) process.exit(prepared.status ?? 1)
}

const native = join(engine, 'native')

// only the engine headers included through modules/canvaskit/peach enter native archives.
export function nativeSkiaEngineHeaders() {
  const prefix = 'modules/canvaskit/peach/'
  const found = spawnSync(
    'git',
    [
      '-C',
      engine,
      'grep',
      '-h',
      '-o',
      '-E',
      `"${prefix}[^"]+"`,
      '--',
      'skia/src',
      'skia/include',
      'skia/modules',
      ':(exclude)skia/modules/canvaskit',
    ],
    { encoding: 'utf8' },
  )
  if (found.status !== 0 && found.status !== 1) throw new Error(found.stderr.trim())
  const pending = found.stdout
    .split('\n')
    .filter(Boolean)
    .map((line) => join(native, line.slice(1 + prefix.length, -1)))
  const headers = new Map<string, Buffer>()
  for (const header of pending) {
    if (headers.has(header)) continue
    const text = readFileSync(header)
    headers.set(header, text)
    for (const [, name] of text
      .toString('utf8')
      .matchAll(/^\s*#\s*include\s+"([^"]+)"/gm)) {
      const local = [
        resolve(dirname(header), name!),
        join(native, name!.replace(prefix, '')),
      ].find(existsSync)
      if (local) pending.push(local)
    }
  }
  return headers
}

let engineHeaders: string | undefined
export function nativeSkiaEngineHeadersHash() {
  if (engineHeaders) return engineHeaders
  const headers = nativeSkiaEngineHeaders()
  const hash = createHash('sha256')
  for (const header of [...headers.keys()].sort())
    hash.update(header.slice(native.length)).update(headers.get(header)!)
  return (engineHeaders = hash.digest('hex'))
}

// perf: build Dawn once for the oldest Mac consumer so One and Duo share the archive.
export const minimumOneMacOS = '26.0'

export function nativeSkiaMacOSTarget(target: string) {
  return target === 'host' && process.platform === 'darwin' ? minimumOneMacOS : ''
}

// archives sit under a key of every input they compile, so checkouts on different inputs keep
// their own and a fleet cache can share them
function nativeSkiaArchiveKey(target: string) {
  // android arm64 uses the same pinned ndk on all hosts; retain the Linux builder's key.
  const args = nativeSkiaArguments(
    target,
    [],
    target === 'android' ? '/build/builders/android/sdk' : undefined,
  )
  return (
    createHash('sha256')
      .update(nativeSkiaTree(target).key)
      // the account path is remapped to /build in every object, so hosts with other user names share
      .update(args.replaceAll(builderHome, '/build'))
      .update(nativeSkiaEngineHeadersHash())
      .update(nativeSkiaMacOSTarget(target))
      .update(target.startsWith('android') ? 'android-elf-archives:flutter-icu-data' : '')
      .digest('hex')
      .slice(0, 16)
  )
}

export function nativeSkiaLibraries(target: string) {
  return join(
    builderHome,
    'builders/canvaskit/closure-native',
    target === 'host' ? 'skia-native-graphite' : `skia-${target}-graphite`,
    nativeSkiaArchiveKey(target),
  )
}

// the ndk the android toolchain installer pins (scripts/ops/beast/android-toolchain.sh)
function androidNdk(sdk = androidSdk()) {
  return join(sdk, 'ndk', androidBunNdk)
}

export function nativeSkiaAndroidNdk(libraries: string) {
  if (!process.env.PEACH_CLOSURE_LIBS) return androidNdk()
  const ndk = readFileSync(join(libraries, 'args.gn'), 'utf8').match(
    /^ndk = "(.*)"$/m,
  )?.[1]
  if (!ndk)
    throw new Error(`native Skia inputs in ${libraries} do not name an Android NDK`)
  return ndk
}

export function nativeSkiaArguments(target: string, includeDirs: string[], sdk?: string) {
  const ios = target === 'ios' || target === 'ios-simulator'
  const android = target === 'android' || target === 'android-x86_64'
  const args = {
    is_official_build: true,
    is_debug: false,
    skia_enable_ganesh: false,
    skia_enable_graphite: true,
    skia_use_dawn: true,
    skia_use_partition_alloc: false,
    skia_use_metal: false,
    skia_use_gl: false,
    skia_use_vulkan: false,
    skia_enable_tools: false,
    skia_enable_pdf: false,
    skia_use_fontconfig: target === 'host' && process.platform === 'linux',
    skia_use_freetype: true,
    skia_use_system_freetype2: false,
    skia_use_freetype_woff2: true,
    skia_use_icu: true,
    skia_use_system_icu: false,
    skia_use_harfbuzz: true,
    skia_use_system_harfbuzz: false,
    skia_use_system_libjpeg_turbo: false,
    skia_use_system_libpng: false,
    skia_use_system_libwebp: false,
    skia_use_system_zlib: false,
    skia_use_expat: android,
    ...(android ? { skia_use_system_expat: false } : {}),
    skia_use_dng_sdk: false,
    skia_use_piex: false,
    skia_enable_skparagraph: true,
    skia_enable_skshaper: true,
    skia_enable_fontmgr_custom_empty: true,
    skia_enable_fontmgr_custom_embedded: true,
    skia_enable_fontmgr_custom_directory: false,
    skia_use_client_icu: false,
    skia_use_icu4x: false,
    skia_use_libgrapheme: false,
    ...(ios
      ? {
          target_os: 'ios',
          target_cpu: 'arm64',
          ios_use_simulator: target === 'ios-simulator',
          ios_min_target: '17.0',
        }
      : android
        ? {
            target_os: 'android',
            target_cpu: target === 'android-x86_64' ? 'x64' : 'arm64',
            ndk: posixSeparators(androidNdk(sdk)),
            ndk_api: androidNdkApi,
          }
        : {}),
    ...(target === 'host' && process.platform === 'linux'
      ? { cc: 'clang', cxx: 'clang++' }
      : {}),
    ...(target === 'host' && process.platform === 'win32'
      ? {
          target_os: 'win',
          target_cpu: 'x64',
          clang_win: process.env.PEACH_WINDOWS_LLVM?.replaceAll('\\', '/'),
          win_vc: process.env.VCINSTALLDIR?.replaceAll('\\', '/').replace(/\/$/, ''),
          win_sdk: process.env.WindowsSdkDir?.replaceAll('\\', '/').replace(/\/$/, ''),
          win_sdk_version: process.env.WindowsSDKVersion?.replace(/[\\/]$/, ''),
          win_toolchain_version: process.env.VCToolsVersion?.trim(),
          dawn_enable_d3d11: false,
          dawn_enable_d3d12: true,
          dawn_enable_vulkan: false,
          skia_enable_svg: true,
          skia_use_expat: true,
          skia_use_system_expat: false,
        }
      : {}),
    // the closure adapter supplies the emscripten header the patched graphite sources include;
    // remap build-machine prefixes so shipped native binaries contain no local home/builder paths
    extra_cflags: [
      ...includeDirs.map((directory) => '-I' + directory.replaceAll('\\', '/')),
      ...(process.platform !== 'win32'
        ? [
            `-ffile-prefix-map=${nativeSkiaTree(target).root}=/build/skia`,
            `-ffile-prefix-map=${builderHome}=/build`,
          ]
        : []),
    ],
  }
  return (
    Object.entries(args)
      .filter(([, value]) => value !== undefined)
      .map(([key, value]) => `${key} = ${JSON.stringify(value)}`)
      .join('\n') + '\n'
  )
}
