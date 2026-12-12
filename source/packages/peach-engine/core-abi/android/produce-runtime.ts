// builds the fixed engine half of a One Android app once: the host libraries linked
// against the Bun template, the compiled Java host and its archives, and the Bun
// template and compiler the installed build writes each app's program with.
// usage: bun produce-runtime.ts <android|android-x86_64> --out <slice> [--work <dir>] [--engine <dir>]
import { execFileSync, spawn } from 'node:child_process'
import {
  copyFileSync,
  existsSync,
  mkdirSync,
  readdirSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { dirname, extname, join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { readCoreABI } from '../apple/runtime'
import { nativeSkiaAndroidNdk, nativeSkiaLibraries } from '../closure/nativeSkia'
import { androidEffectArchives } from './archive-inputs'
import { androidHostJavaSources, androidNoNativeSources } from './host-apk'
import { compileAndroidHostClasses } from './host-classes'
import { linkAndroidHost } from './link-host'
import { restoreLinuxVMKernel } from './linux-vm/kernel'
import {
  androidModuleArchiveDirectory,
  buildAndroidKotlinSources,
} from './native-sources'
import { androidNitroInputs } from './nitro-inputs'
import { buildAndroidNitroPackages, linkAndroidNitroAddon } from './nitro-packages'
import { sdkTools } from './package-apk'
import {
  androidBunCompilerFiles,
  androidBunNdk,
  restoreAndroidBunEngine,
} from './prepare-bun-engine'
import { androidABI, androidHostKey, writeAndroidRuntime } from './runtime'

const repo = resolve(import.meta.dirname, '../../../..')
const { positionals, values } = parseArgs({
  allowPositionals: true,
  options: {
    out: { type: 'string' },
    work: { type: 'string' },
    engine: { type: 'string' },
  },
})
const [target] = positionals
if ((target !== 'android' && target !== 'android-x86_64') || !values.out)
  throw new Error(
    'usage: produce-runtime.ts <android|android-x86_64> --out <slice> [--work <dir>] [--engine <dir>]',
  )
const sdk = process.env.ANDROID_HOME
if (!sdk) throw new Error('source the Android SDK environment first')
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
const javaAndArchivesPromise = Promise.all([
  buildAndroidKotlinSources({
    app: repo,
    sources: [],
    inputs: modules,
    ndk,
    appModules: { sources: [], archives: [], maven: [] },
  }),
  androidEffectArchives(),
]).then(([, effectArchives]) => {
  const moduleArchives = join(modules, androidModuleArchiveDirectory)
  const archives = [
    ...readdirSync(moduleArchives)
      .sort()
      .map((file) => join(moduleArchives, file)),
    ...effectArchives,
  ]
  const { api, tools } = sdkTools(37)
  const classes = compileAndroidHostClasses({
    sources: androidHostJavaSources({
      oneActivity: false,
      reactActivity: false,
      plainPush: false,
      languageModel: false,
    }),
    stub: androidNoNativeSources,
    jars: archives.filter((file) => extname(file) === '.jar'),
    archives: archives.filter((file) => extname(file) === '.aar'),
    api,
    tools,
    output: join(work, 'host.jar'),
  })
  return { archives, classes }
})

const enginePromise = values.engine
  ? Promise.resolve(resolve(values.engine))
  : restoreAndroidBunEngine(target)

const nativePromise = (async () => {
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
  const repoRequire = createRequire(join(repo, 'package.json'))
  const nitroRoot = dirname(
    repoRequire.resolve('react-native-nitro-modules/package.json'),
  )
  const nitro = {
    library: join(work, 'libpeachnitro.so'),
    version: repoRequire('react-native-nitro-modules/package.json').version,
    reactNative: repoRequire('react-native/package.json').version,
  }
  const built = await buildAndroidNitroPackages({
    app: repo,
    roots: [],
    nitro: nitroRoot,
    reactNative: nitro.reactNative,
    abi,
    ndk,
    work,
  })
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
    jscHeaders: join(engine, 'jsc'),
    embedHeaders: engine,
    libraries: link,
    output: nitro.library,
  })
  return { engine, features, hosts, nitro }
})()

const [{ engine, features, hosts, nitro }, { archives, classes }, kernel] =
  await Promise.all([nativePromise, javaAndArchivesPromise, restoreLinuxVMKernel()])

const { bun: compiler, sysroot, emulator } = androidBunCompilerFiles(engine, target)
const sysrootFiles = readdirSync(sysroot, { recursive: true, encoding: 'utf8' })
  .filter((file) => statSync(join(sysroot, file)).isFile())
  .sort()
for (const file of [...Object.values(hosts), classes])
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
    classes,
    archives,
    nitro,
    features: [...features, 'bundledAssets'],
  }),
)
