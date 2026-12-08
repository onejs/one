// builds the fixed engine half of a One Android app once: the host libraries linked
// against the Bun template, the compiled Java host and its archives, and the Bun
// template and compiler the installed build writes each app's program with.
// usage: bun produce-runtime.ts <android|android-x86_64> --out <slice> [--work <dir>] [--engine <dir>]
import { spawn } from 'node:child_process'
import { existsSync, mkdirSync, readdirSync, statSync } from 'node:fs'
import { extname, join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { readCoreABI } from '../apple/runtime'
import { nativeSkiaAndroidNdk, nativeSkiaLibraries } from '../closure/nativeSkia'
import { androidEffectArchives } from './archive-inputs'
import { androidHostJavaSources, androidNoNativeSources } from './host-apk'
import { compileAndroidHostClasses } from './host-classes'
import { linkAndroidHost } from './link-host'
import {
  androidModuleArchiveDirectory,
  buildAndroidKotlinSources,
} from './native-sources'
import { sdkTools } from './package-apk'
import {
  androidBunCompiler,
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
if (!values.engine && target === 'android-x86_64')
  throw new Error('--engine must point to the x86_64 Bun template and compiler')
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
  : restoreAndroidBunEngine()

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
  return { engine, features, hosts }
})()

const [{ engine, features, hosts }, { archives, classes }] = await Promise.all([
  nativePromise,
  javaAndArchivesPromise,
])

const [emulator, , sysroot, compiler] = androidBunCompiler(engine, target)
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
    sysroot,
    sysrootFiles,
    hosts,
    classes,
    archives,
    features: [...features, 'bundledAssets'],
  }),
)
