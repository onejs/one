// builds the fixed engine half of a One Android app once: the host libraries linked
// against the Bun template, the compiled Java host and its archives, and the Bun
// template and compiler the installed build writes each app's program with.
// usage: bun produce-runtime.ts <android|android-x86_64> --out <slice> [--work <dir>] [--engine <dir>] [--react-native]
import { execFileSync, spawn } from 'node:child_process'
import {
  copyFileSync,
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { basename, dirname, extname, join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { unzipSync, zipSync } from 'fflate'
import { readCoreABI } from '../apple/runtime'
import { nativeSkiaAndroidNdk, nativeSkiaLibraries } from '../closure/nativeSkia'
import { ktx2, physics } from '../world/libraries'
import { androidEffectArchives } from './archive-inputs'
import { androidGameLibrary } from './gameLibraries'
import {
  androidHostJavaSources,
  androidLinkedServices,
  androidNoNativeSources,
  type AndroidLinked,
} from './host-apk'
import { compileAndroidHostClasses } from './host-classes'
import { linkAndroidHost } from './link-host'
import { restoreLinuxVMKernel } from './linux-vm/kernel'
import {
  androidModuleArchiveDirectory,
  buildAndroidKotlinSources,
} from './native-sources'
import { androidNitroInputs } from './nitro-inputs'
import { buildAndroidNitroPackages, linkAndroidNitroAddon } from './nitro-packages'
import { androidKeyboardPackage } from './one-services'
import { sdkTools } from './package-apk'
import { androidBunCompilerFiles, restoreAndroidBunEngine } from './prepare-bun-engine'
import { androidABI, androidHostKey, writeAndroidRuntime } from './runtime'
import { androidBunNdk, androidSdk } from './sdk'
import { resolveAndroidServices } from './service-inputs'

const repo = resolve(import.meta.dirname, '../../../..')
const { positionals, values } = parseArgs({
  allowPositionals: true,
  options: {
    out: { type: 'string' },
    work: { type: 'string' },
    engine: { type: 'string' },
    'react-native': { type: 'boolean', default: false },
  },
})
const [target] = positionals
if ((target !== 'android' && target !== 'android-x86_64') || !values.out)
  throw new Error(
    'usage: produce-runtime.ts <android|android-x86_64> --out <slice> [--work <dir>] [--engine <dir>] [--react-native]',
  )
const reactNative = values['react-native']
const sdk = androidSdk()
const work = resolve(values.work ?? values.out + '.work')
const abi = androidABI(target)
const ndk = process.env.ANDROID_NDK_ROOT ?? join(sdk, 'ndk', androidBunNdk)
const core = join(work, 'core')
const env = { ...process.env, ANDROID_NDK_ROOT: ndk, PEACH_CLOSURE_OUT: core }
const runAsync = (...args: string[]) =>
  new Promise<void>((resolveRun, rejectRun) => {
    const child = spawn(process.execPath, ['--no-env-file', ...args], {
      cwd: repo,
      env,
      stdio: 'inherit',
    })
    child.on('error', rejectRun)
    child.on('close', (code) => {
      if (code === 0) resolveRun()
      else rejectRun(new Error(`${args[0]} exited ${code ?? 'null'}`))
    })
  })
mkdirSync(work, { recursive: true })

const modules = join(work, 'modules')
const archivesPromise = Promise.all([
  buildAndroidKotlinSources({
    app: repo,
    sources: [],
    inputs: modules,
    ndk,
    appModules: { sources: [], archives: [], maven: [] },
    omitRegistry: true,
  }),
  androidEffectArchives(),
]).then(([, effectArchives]) => {
  const moduleArchives = join(modules, androidModuleArchiveDirectory)
  return [
    ...readdirSync(moduleArchives)
      .sort()
      .map((file) => join(moduleArchives, file)),
    ...effectArchives,
  ]
})

const enginePromise = values.engine
  ? Promise.resolve(resolve(values.engine))
  : restoreAndroidBunEngine(target)

const nativePromise = (async () => {
  const repoRequire = createRequire(join(repo, 'package.json'))
  const nitroRoot = dirname(
    repoRequire.resolve('react-native-nitro-modules/package.json'),
  )
  const nitro = {
    library: join(work, 'libpeachnitro.so'),
    version: repoRequire('react-native-nitro-modules/package.json').version,
    reactNative: repoRequire('react-native/package.json').version,
  }
  // Nitro's Gradle/CMake build is independent of core Skia and host linking; overlap it.
  const nitroBuiltPromise = buildAndroidNitroPackages({
    app: repo,
    roots: reactNative ? [androidKeyboardPackage(work, nitroRoot)] : [],
    nitro: nitroRoot,
    reactNative: nitro.reactNative,
    abi,
    ndk,
    work,
  })
  const coreAndHostsPromise = (async () => {
    await runAsync(join(import.meta.dirname, '../closure/prepare-native.ts'), target)
    await runAsync(join(import.meta.dirname, '../closure/build.ts'), target, 'library')
    const engine = await enginePromise
    const libraries = process.env.PEACH_CLOSURE_LIBS ?? nativeSkiaLibraries(target)
    const linkNdk = nativeSkiaAndroidNdk(libraries)
    const arch = target === 'android' ? 'aarch64' : 'x86_64'
    const compiler = join(
      linkNdk,
      'toolchains/llvm/prebuilt',
      process.platform === 'darwin' ? 'darwin-x86_64' : 'linux-x86_64',
      'bin',
      `${arch}-linux-android29-clang++`,
    )
    await runAsync(
      join(import.meta.dirname, '../markdown/build.ts'),
      'android',
      join(core, target, 'markdown'),
      compiler,
    )
    const features = ['drawing']
    const hosts: Record<string, string> = {}
    await Promise.all(
      [[], features].map(async (set) => {
        const key = androidHostKey(set)
        const inputs = join(work, 'host-' + key)
        await linkAndroidHost({
          target,
          corePath: join(core, target),
          bunLibrary: join(engine, 'libbun.so'),
          jscHeaders: join(engine, 'jsc'),
          embedHeaders: engine,
          inputs,
          drawing: set.includes('drawing'),
          markdownReady: true,
        })
        hosts[key] = join(inputs, 'lib', abi, 'libpeach.so')
      }),
    )
    const gameLibraries: Record<string, string> = {}
    for (const library of [physics, ktx2])
      gameLibraries[library.name] = await androidGameLibrary(library, {
        target,
        ndk,
        engine,
        output: join(work, 'game'),
      })
    return { engine, compiler, features, hosts, gameLibraries }
  })()
  const [{ engine, compiler, features, hosts, gameLibraries }, built] = await Promise.all(
    [coreAndHostsPromise, nitroBuiltPromise],
  )
  const link = join(work, 'nitro-link')
  mkdirSync(link, { recursive: true })
  for (const [library, archive] of [
    ['libNitroModules.so', 'react-native-nitro-modules-release.aar'],
    ['libjsi.so', `react-android-${nitro.reactNative}-release.aar`],
  ] as const) {
    const source = built.files.find((file) => file.endsWith('/' + archive))
    if (!source) throw new Error('Nitro build produced no ' + archive)
    writeFileSync(
      join(link, library),
      execFileSync('unzip', ['-p', source, `jni/${abi}/${library}`], {
        maxBuffer: 64 * 1024 * 1024,
      }),
    )
  }
  copyFileSync(hosts.plain!, join(link, 'libpeach.so'))
  copyFileSync(join(engine, 'libbun.so'), join(link, 'libbun.so'))
  await linkAndroidNitroAddon({
    compiler,
    nitroFlags: await androidNitroInputs(repo, compiler, true),
    reactModules: reactNative ? { archives: built.files, abi } : undefined,
    jscHeaders: join(engine, 'jsc'),
    embedHeaders: engine,
    libraries: link,
    output: nitro.library,
  })
  return { engine, features, hosts, gameLibraries, nitro, nitroArchives: built.files }
})()

const [
  { engine, features, hosts, gameLibraries, nitro, nitroArchives },
  archives,
  kernel,
] = await Promise.all([nativePromise, archivesPromise, restoreLinuxVMKernel()])

const runtimeArchives = reactNative
  ? reactNativeArchives(archives, nitroArchives)
  : archives
const { api, tools } = sdkTools(37)
const unlinked: AndroidLinked = {
  billing: false,
  review: false,
  camera: false,
  video: false,
  push: false,
  languageModel: false,
  maps: false,
  integrity: false,
}
const hostClasses = (
  linked: AndroidLinked,
  libraries: readonly string[],
  outputs: { file: string; classes: RegExp }[],
) =>
  compileAndroidHostClasses({
    sources: androidHostJavaSources({
      oneActivity: false,
      reactActivity: reactNative,
      linked,
    }),
    stub: androidNoNativeSources(unlinked),
    jars: libraries.filter((file) => extname(file) === '.jar'),
    archives: libraries.filter((file) => extname(file) === '.aar'),
    api,
    tools,
    outputs,
  })
const services = Object.fromEntries(
  androidLinkedServices.map(({ name }) => [
    name,
    {
      linked: join(work, `host-${name}-linked.jar`),
      unlinked: join(work, `host-${name}-unlinked.jar`),
    },
  ]),
)
const serviceClasses = (state: 'linked' | 'unlinked') =>
  androidLinkedServices.map((service) => ({
    file: services[service.name]![state],
    classes: service.classes,
  }))
const classes = join(work, 'host.jar')
// the shared host jar includes the player for apps that link video at packaging.
hostClasses({ ...unlinked, video: true }, runtimeArchives, [
  ...serviceClasses('unlinked'),
  { file: classes, classes: /^/ },
])
const { libraries, serviceLock } = await resolveAndroidServices(
  androidLinkedServices.map((service) => service.library),
  runtimeArchives,
  !reactNative,
)
hostClasses(
  { ...unlinked, push: true, languageModel: true, maps: true, integrity: true },
  libraries,
  serviceClasses('linked'),
)

const { bun: compiler, sysroot, emulator } = androidBunCompilerFiles(engine, target)
const sysrootFiles = readdirSync(sysroot, { recursive: true, encoding: 'utf8' })
  .filter((file) => statSync(join(sysroot, file)).isFile())
  .sort()
for (const file of [
  ...Object.values(hosts),
  classes,
  ...Object.values(services).flatMap(({ linked, unlinked }) => [linked, unlinked]),
])
  if (!existsSync(file)) throw new Error('Android runtime input missing: ' + file)
console.log(
  writeAndroidRuntime(values.out, {
    target,
    abi: readCoreABI(join(repo, 'packages/peach-engine/native/core/peach_core.h')),
    ndk: androidBunNdk,
    template: join(engine, 'libbun.so'),
    compiler,
    emulator,
    kernel,
    sysroot,
    sysrootFiles,
    hosts,
    gameLibraries,
    classes,
    services,
    serviceLock,
    archives: runtimeArchives,
    nitro,
    features: [...features, 'bundledAssets', ...(reactNative ? ['reactNative'] : [])],
  }),
)

// a react native runtime also carries the react-android and nitro archives its
// react activity links. one that shares classes with the plain archives is left out,
// unless it is a newer version of that same library (soloader 0.12 for react native's
// SoLoader.init(Context, SoMapping) over the plain 0.11), which replaces it as gradle
// resolves one version
function reactNativeArchives(plain: string[], nitro: string[]) {
  const owners = new Map<string, string>()
  for (const file of plain)
    for (const name of archiveClasses(file, work)) owners.set(name, file)
  const names = new Set(plain.map((file) => basename(file)))
  const replaced = new Set<string>()
  const added: string[] = []
  for (const file of nitro) {
    if (names.has(basename(file))) continue
    const shared = new Set(
      archiveClasses(file, work).flatMap((name) => owners.get(name) ?? []),
    )
    const library = archiveVersion(file)
    if (
      [...shared].every((old) => {
        const installed = archiveVersion(old)
        return (
          installed.name === library.name &&
          Bun.semver.order(library.version, installed.version) > 0
        )
      })
    ) {
      for (const old of shared) replaced.add(old)
      added.push(file)
    }
  }
  return [...plain.filter((file) => !replaced.has(file)), ...added.map(withoutPrefab)]
}

// prefab carries C++ headers for native builds against the library; app Nitro packages
// build against their own node_modules, and a release ships no source
function withoutPrefab(file: string) {
  const entries = unzipSync(readFileSync(file))
  const keys = Object.keys(entries)
  if (!keys.some((entry) => entry.startsWith('prefab/'))) return file
  const filtered: Record<string, Uint8Array> = {}
  for (const key of keys) {
    if (!key.startsWith('prefab/')) filtered[key] = entries[key]!
  }
  const copy = join(work, 'react-native-archives', basename(file))
  mkdirSync(dirname(copy), { recursive: true })
  writeFileSync(copy, zipSync(filtered, { level: 6 }))
  return copy
}

function archiveVersion(file: string) {
  const [, name = file, version = '0'] =
    basename(file).match(/^(.+?)-(\d[\w.-]*?)\.(?:aar|jar)$/) ?? []
  return { name, version }
}

function archiveClasses(file: string, work: string) {
  const list = (jar: string) =>
    execFileSync('unzip', ['-Z1', jar], { encoding: 'utf8', maxBuffer: 64 * 1024 * 1024 })
      .split('\n')
      .filter((name) => name.endsWith('.class'))
  if (extname(file) === '.jar') return list(file)
  const entries = execFileSync('unzip', ['-Z1', file], { encoding: 'utf8' }).split('\n')
  if (!entries.includes('classes.jar')) return []
  const bytes = execFileSync('unzip', ['-p', file, 'classes.jar'], {
    maxBuffer: 256 * 1024 * 1024,
  })
  // a zip with no entries is its 22-byte end record alone, which unzip rejects
  if (bytes.length <= 22) return []
  const jar = join(work, 'archive-classes.jar')
  writeFileSync(jar, bytes)
  return list(jar)
}
