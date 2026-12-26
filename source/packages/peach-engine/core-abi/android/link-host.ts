import { execFileSync, spawn } from 'node:child_process'
import {
  mkdirSync,
  mkdtempSync,
  readdirSync,
  realpathSync,
  renameSync,
  rmSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { availableParallelism } from 'node:os'
import { basename, dirname, join, resolve } from 'node:path'
import { loadOneOptions } from '@one/bundler/project-options'
import {
  readAndroidModulesPlan,
  type AndroidModuleInputs,
} from '../../../one-native-engine/src/androidModuleInputs'
import { androidKotlinSourceFiles } from '../../../one-v3/src/build/android/androidKotlinRoutes'
import {
  nativeSkiaAndroidNdk,
  nativeSkiaArguments,
  nativeSkiaLibraries,
  nativeSkiaTree,
} from '../closure/nativeSkia'
import { createObjectCompiler } from '../closure/objectCompiler'
import { skiaDrawingModules } from '../closure/skiaDrawingModules'
import { drawingBindingSources } from '../drawing/binding-sources'
import { buildAndroidKotlinSources } from './native-sources'
import { androidNitroInputs } from './nitro-inputs'
import { stageOneAndroidServices } from './one-services'
import { androidABI, type AndroidRuntimeTarget } from './runtime'
import { androidClang, androidNdkTool } from './sdk'
import { androidSQLiteInputs } from './sqlite-inputs'

export async function linkAndroidHost({
  target,
  corePath,
  bunLibrary,
  jscHeaders,
  embedHeaders,
  inputs,
  nitroApp,
  appModules = false,
  androidModules,
  drawing = false,
  oneServices = false,
  sharedNitro = oneServices,
  sqlite = false,
  omittedServices,
  markdownReady = false,
}: {
  target: AndroidRuntimeTarget
  corePath: string
  bunLibrary: string
  jscHeaders: string
  embedHeaders: string
  inputs: string
  nitroApp?: string
  appModules?: boolean
  androidModules?: AndroidModuleInputs
  drawing?: boolean
  oneServices?: boolean
  sharedNitro?: boolean
  sqlite?: boolean
  omittedServices?: ReadonlySet<string>
  markdownReady?: boolean
}) {
  if (appModules && oneServices)
    throw new Error('Android app modules require the standalone host')
  const libraries = process.env.PEACH_CLOSURE_LIBS ?? nativeSkiaLibraries(target)
  const skia = process.env.PEACH_CLOSURE_SKIA ?? nativeSkiaTree(target).skia
  const ndk = nativeSkiaAndroidNdk(libraries)
  const abi = androidABI(target)
  const clang = androidClang(ndk, target)
  const host = import.meta.dirname
  const markdown = join(host, '../markdown')
  const markdownBuild = join(corePath, 'markdown')
  if (!markdownReady) {
    execFileSync(
      process.execPath,
      [join(markdown, 'build.ts'), target, markdownBuild, clang.cxx],
      { stdio: 'inherit', windowsHide: true },
    )
  }
  const pathOps = join(libraries, 'obj/src/pathops')
  const archives = readdirSync(libraries)
    .sort()
    .filter(
      (name) =>
        /^lib.*\.a$/.test(name) &&
        !/(allocator|raw_ptr|skottie|sksg|skresources|skparagraph)/.test(name) &&
        // the separate tint archive builds skslc for the host. dawn includes android tint.
        name !== 'libtint_combined.a',
    )
    .map((name) => join(libraries, name))
  const output = resolve(inputs, 'lib', abi)
  mkdirSync(output, { recursive: true })
  const sqliteBuild =
    sqlite && nitroApp ? await androidSQLiteInputs(nitroApp, clang) : null
  if (oneServices && nitroApp) {
    const app = resolve(nitroApp)
    const options = await loadOneOptions(app)
    await stageOneAndroidServices(
      nitroApp,
      resolve(inputs),
      abi,
      ndk,
      sqliteBuild,
      (options.nativeCompiler?.iosNitroModules ?? []).map((entry) =>
        resolve(app, typeof entry === 'string' ? entry : entry.path),
      ),
      omittedServices,
    )
    const plan = androidModules ?? readAndroidModulesPlan(resolve(inputs))
    if (plan && (plan.maven.length || plan.archives.length))
      throw new Error(
        'Android Maven and archive dependencies in one.android.json require native.reactNative: false',
      )
    const sources = plan?.sources ?? (await androidKotlinSourceFiles(app, options))
    if (sources.length)
      await buildAndroidKotlinSources({
        app,
        sources,
        imported: plan?.imported,
        inputs,
        ndk,
      })
  }
  if (appModules && nitroApp) {
    const app = resolve(nitroApp)
    const modules = androidModules ?? readAndroidModulesPlan(resolve(inputs))
    if (!modules || !modules.sources.length)
      throw new Error('No imported Android Kotlin modules found for --app-modules')
    await buildAndroidKotlinSources({
      app,
      sources: modules.sources,
      imported: modules.imported,
      inputs,
      ndk,
      appModules: modules,
    })
  }
  const pending = join(output, `libpeach-${process.pid}.so`)
  const pendingEngine = join(output, `libbun-${process.pid}.so`)
  const nitro =
    nitroApp && (!appModules || sharedNitro || sqlite)
      ? [
          ...(await androidNitroInputs(nitroApp, clang, sharedNitro)),
          join(host, 'PeachAdaptive.cpp'),
          join(host, 'PeachNitro.cpp'),
          join(host, '../native/jsi/JscRuntime.cpp'),
        ]
      : []
  const opSQLite = sqliteBuild
    ? [
        ...sqliteBuild.inputs,
        join(host, 'PeachSQLite.cpp'),
        oneServices ? join(output, 'libOneAndroidServices.so') : sqliteBuild.engine,
      ]
    : []
  const drawingInputs: string[] = []
  const drawingLibraries: string[] = []
  if (drawing) {
    const compilerVersion = execFileSync(
      clang.cxx,
      [clang.target, '-fPIC', '--version'],
      { encoding: 'utf8', windowsHide: true },
    )
    const slots = Math.max(
      1,
      Number(process.env.TM_EXEC_CPU_CORES) ||
        Number(process.env.CONTRAST_HEAVY_CPU_CORES) ||
        availableParallelism(),
    )
    drawingLibraries.push(
      ...(await skiaDrawingModules(
        realpathSync(skia),
        nativeSkiaArguments(target, []),
        join(host, '../closure/emscripten'),
        '',
        compilerVersion,
        slots,
        clang.ar,
        false,
        'shaping',
      )),
    )
    const require = createRequire(import.meta.url)
    const cpp = join(dirname(require.resolve('react-native-skia/package.json')), 'cpp')
    const react = join(
      dirname(require.resolve('react-native/package.json')),
      'ReactCommon',
    )
    drawingInputs.push(
      '-DPEACH_ANDROID_DRAWING=1',
      '-DSK_GRAPHITE',
      '-I' + cpp,
      '-I' + react,
      '-I' + join(react, 'jsi'),
      '-I' + join(react, 'callinvoker'),
      join(host, 'PeachDrawing.cpp'),
      ...drawingBindingSources.map((name) => join(cpp, name)),
    )
    if (nitro.length === 0) {
      drawingInputs.push(
        join(host, '../native/jsi/JscRuntime.cpp'),
        join(react, 'jsi/jsi/jsi.cpp'),
      )
    }
  }
  const runAsync = (command: string, args: string[]) =>
    new Promise<void>((resolveRun, rejectRun) => {
      const child = spawn(command, args, { stdio: 'inherit', windowsHide: true })
      child.on('error', rejectRun)
      child.on('close', (code) => {
        if (code === 0) resolveRun()
        else rejectRun(new Error(`${command} exited ${code ?? 'null'}`))
      })
    })
  const extraCompileFlags: string[] = []
  const extraSources: Array<{ source: string; extra: string[] }> = []
  const extraLinkInputs: string[] = []
  const collectInputs = (items: readonly string[]) => {
    for (let i = 0; i < items.length; i++) {
      const item = items[i]!
      if (item === '-I' && i + 1 < items.length) {
        extraCompileFlags.push(item, items[++i]!)
      } else if (item.startsWith('-I') || item.startsWith('-D')) {
        extraCompileFlags.push(item)
      } else if (item.endsWith('.cpp') || item.endsWith('.cc') || item.endsWith('.cxx')) {
        extraSources.push({ source: item, extra: [] })
      } else if (item.endsWith('.mm')) {
        extraSources.push({ source: item, extra: ['-x', 'c++'] })
      } else {
        extraLinkInputs.push(item)
      }
    }
  }
  collectInputs(nitro)
  collectInputs(opSQLite)
  collectInputs(drawingInputs)

  const compileFlags = [
    clang.target,
    '-std=c++20',
    '-fPIC',
    '-O2',
    '-ffunction-sections',
    '-fdata-sections',
    '-I',
    resolve(corePath),
    '-I',
    resolve(jscHeaders),
    '-I',
    resolve(embedHeaders),
    '-I',
    skia,
    '-I',
    join(skia, 'third_party/externals/dawn/include'),
    '-I',
    join(libraries, 'gen/third_party/dawn/include'),
    '-DPEACH_WEBGPU_HOST_LAYERS=1',
    ...extraCompileFlags,
  ]
  const hostSources: Array<{ source: string; extra: string[] }> = [
    { source: join(host, '../gpu/webgpu_jsc.mm'), extra: ['-x', 'c++'] },
    { source: join(host, 'PeachGPU.cpp'), extra: [] },
    { source: join(host, 'PeachRuntime.cpp'), extra: [] },
    { source: join(host, 'PeachJava.cpp'), extra: [] },
    { source: join(host, '../native/PeachHostLoop.cpp'), extra: [] },
    { source: join(markdown, 'host-markdown.cpp'), extra: [] },
    { source: join(host, 'PeachMount.cpp'), extra: [] },
    { source: join(host, '../world/player.cpp'), extra: [] },
    { source: join(host, 'PeachText.cpp'), extra: [] },
    ...extraSources,
  ]
  const objDir = mkdtempSync(join(output, '.host-obj-'))
  try {
    const version = execFileSync(clang.cxx, [clang.target, '--version'], {
      encoding: 'utf8',
      windowsHide: true,
    }).trim()
    const compileObject = createObjectCompiler({
      output: objDir,
      repo: resolve(host, '../../../..'),
      compiler: clang.cxx,
      version,
      mode: `android-host-${target}`,
      portablePrefixes: [
        [ndk, '<ndk>'],
        [skia, '<skia>'],
        [libraries, '<libs>'],
        [resolve(corePath), '<core>'],
        [resolve(jscHeaders), '<jsc>'],
        [resolve(embedHeaders), '<embed>'],
      ],
      run: runAsync,
    })
    const slots = Math.max(
      1,
      Math.min(
        Number(process.env.TM_EXEC_CPU_CORES) ||
          Number(process.env.CONTRAST_HEAVY_CPU_CORES) ||
          availableParallelism(),
        16,
      ),
    )
    const objects = hostSources.map(({ source }, index) =>
      join(objDir, `${index}-${basename(source)}.o`),
    )
    let next = 0
    const worker = async () => {
      while (next < hostSources.length) {
        const index = next++
        const { source, extra } = hostSources[index]!
        await compileObject(source, objects[index]!, compileFlags, extra)
      }
    }
    await Promise.all(Array.from({ length: Math.min(slots, hostSources.length) }, worker))
    await Promise.all([
      runAsync(clang.cxx, [
        clang.target,
        '-shared',
        '-fPIC',
        '-O2',
        ...(sharedNitro ? [] : ['-static-libstdc++']),
        '-Wl,--no-undefined',
        '-Wl,-O2,--gc-sections',
        // the functions a launch runs sit together, so it loads those and not the 64 KB around each.
        // they keep the linker's own order: sorted by first use, a launch takes longer
        '-Wl,--symbol-ordering-file=' + join(host, 'startup.order'),
        '-Wl,--no-warn-symbol-ordering',
        // the app strips it, keeping this copy to symbolicate the crashes of its build
        '-Wl,--build-id=sha1',
        '-Wl,--pack-dyn-relocs=android+relr',
        '-Wl,-z,max-page-size=16384',
        '-Wl,--version-script=' + join(host, 'exports.map'),
        ...objects,
        ...extraLinkInputs,
        resolve(corePath, 'libpeach-core.a'),
        join(markdownBuild, 'libpeachmarkdown.a'),
        ...readdirSync(pathOps)
          .sort()
          .filter((name) => name.endsWith('.o'))
          .map((name) => join(pathOps, name)),
        '-Wl,--start-group',
        ...archives,
        ...drawingLibraries,
        '-Wl,--end-group',
        resolve(bunLibrary),
        ...(sharedNitro
          ? ['libNitroModules.so', 'libjsi.so'].map((name) => join(output, name))
          : []),
        '-ldl',
        '-landroid',
        '-ljnigraphics',
        '-llog',
        '-o',
        pending,
      ]),
      runAsync(androidNdkTool(ndk, 'llvm-strip'), [
        '--strip-all',
        '-o',
        pendingEngine,
        resolve(bunLibrary),
      ]),
    ])
    renameSync(pendingEngine, join(output, 'libbun.so'))
    renameSync(pending, join(output, 'libpeach.so'))
  } finally {
    rmSync(objDir, { recursive: true, force: true })
    rmSync(pending, { force: true })
    rmSync(pendingEngine, { force: true })
  }
}

if (import.meta.main) {
  const args = process.argv.slice(2)
  const appModules = args.includes('--app-modules')
  const drawing = args.includes('--drawing')
  const oneServices = args.includes('--one-services')
  const sharedNitro = args.includes('--shared-nitro')
  const sqlite = args.includes('--op-sqlite')
  const [target, corePath, bunLibrary, jscHeaders, embedHeaders, inputs, nitroApp] =
    args.filter(
      (arg) =>
        arg !== '--shared-nitro' &&
        arg !== '--op-sqlite' &&
        arg !== '--one-services' &&
        arg !== '--app-modules' &&
        arg !== '--drawing',
    )
  if (
    (target !== 'android' && target !== 'android-x86_64') ||
    !corePath ||
    !bunLibrary ||
    !jscHeaders ||
    !embedHeaders ||
    !inputs ||
    ((oneServices || sharedNitro || sqlite || appModules) && !nitroApp)
  ) {
    throw new Error(
      'usage: android/link-host.ts <target> <core-directory> <libbun.so> <jsc-headers> <embed-headers> <native-inputs> [app [--one-services | --shared-nitro] [--op-sqlite] [--app-modules]] [--drawing]',
    )
  }

  await linkAndroidHost({
    target,
    corePath,
    bunLibrary,
    jscHeaders,
    embedHeaders,
    inputs,
    nitroApp,
    appModules,
    drawing,
    oneServices,
    sharedNitro: oneServices || sharedNitro,
    sqlite,
  })
}
