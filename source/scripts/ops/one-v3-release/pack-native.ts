import { execFileSync, spawn } from 'node:child_process'
import {
  constants,
  createWriteStream,
  existsSync,
  readdirSync,
  readFileSync,
  statSync,
} from 'node:fs'
import {
  copyFile,
  cp,
  mkdir,
  mkdtemp,
  readFile,
  readdir,
  realpath,
  rm,
  writeFile,
} from 'node:fs/promises'
import { builtinModules, createRequire, isBuiltin } from 'node:module'
import {
  basename,
  dirname,
  extname,
  isAbsolute,
  join,
  relative,
  resolve,
} from 'node:path'
import { parseArgs } from 'node:util'
import { SourceEdits } from '@one/bundler/source-edits'
import { build, transform, type Loader } from 'esbuild'
import { z } from 'zod'
import { createModuleResolver } from '../../../packages/one-bundler/src/moduleResolver'
import { parseSync, Visitor, type Argument } from '../../../packages/one-bundler/src/oxc'
import {
  nativeArchiveStem,
  nativeTargetSlices,
  oneRuntimePackageName,
} from '../../../packages/one-native-engine/src/nativeRelease'
import { sdkGeneratorRevision } from '../../../packages/one-v3/native/apple/sdk-generator/cache'
import { compileLinuxVMLauncher } from '../../../packages/peach-engine/core-abi/android/linux-vm/kernel'
import { androidRuntimeManifest } from '../../../packages/peach-engine/core-abi/android/runtime'
import {
  appleRuntimeManifest,
  readCoreABI,
  readSDKRuntimeSource,
  readSDKSourceFile,
} from '../../../packages/peach-engine/core-abi/apple/runtime'
import {
  sdkGeneratorDirectory,
  sdkRuntimeFile,
  typedSdkFrameworks,
} from '../../../packages/peach-engine/core-abi/build/one-sdk'
import {
  linuxRuntimeManifest,
  linuxRuntimePackageName,
  verifyLinuxRuntime,
} from '../../../packages/peach-engine/core-abi/linux/runtime'
import {
  verifyWindowsRuntime,
  windowsRuntimePackage,
} from '../../../packages/peach-engine/core-abi/windows/runtime'
import {
  assertWasmCustomSections,
  assertWasmSourceProtection,
} from '../../../packages/peach-engine/scripts/canvaskit-wasm-guard'
import { wasmSections } from '../../../packages/peachsim/src/wasm-binary-sections'
import {
  assertJavaScriptSourceProtection,
  javaScriptSourceProtectionFailures,
} from '../../lib/javascript-source-protection'
import { cssPropertyTypes } from './css-property-types'
import { enterOneBun } from './host-bun'
import { isEngineSourcePath, packedCompilerPath } from './native-compiler-root'
import { oxcVendorPath, packOxc } from './pack-oxc'
import { copyVendorLicenses } from './vendor-licenses'

const repo = resolve(import.meta.dir, '../../..')
const packages = join(repo, 'packages')
const engine = 'packages/peach-engine/core-abi'
const cssTreeEntry = engine + '/web/css-tree-native.ts'
const cli = join(repo, engine, 'apple/cli.ts')
const headlessIOS = join(repo, 'packages/one-v3/src/testing/headlessIOSBuild.ts')
const frameworkFiles = join(repo, 'packages/one-bundler/src/frameworkFiles.ts')
// signs, archives, exports or installs a device app built by buildAppleApp
const iosRelease = join(repo, 'packages/one-v3/src/build/ios/iosRelease.ts')
const iosDevice = join(repo, 'packages/one-v3/src/build/ios/iosDevice.ts')
const androidCli = join(repo, engine, 'android/cli.ts')
const linuxCli = join(repo, engine, 'linux/cli.ts')
const windowsCli = join(repo, engine, 'windows/cli.ts')
const scriptPattern = /\.[cm]?[jt]sx?$/
const vendorDirectory = 'vendor'
// aot resolves the reconciler's versioned files for the typed overlays. the
// react native service driver imports the nitro modules proxy the runtime links.
// one's react native animation and worklet adapters build on reanimated's sources.
const installedDependencies = new Set([
  'react',
  'react-dom',
  'react-reconciler',
  'react-native-nitro-modules',
  'react-native-reanimated',
  'react-native-worklets',
])
const vendorAssets = new Set([
  '@resvg/resvg-wasm/index_bg.wasm',
  '@fontsource/arimo/files/arimo-latin-400-normal.woff2',
])
const appDependencies =
  /^(?:@react-native\/|@react-navigation\/|react-native(?:-|$)|abort-controller$|typegpu$)/
const hostPreludes = ['ios', 'macos', 'android'].map(
  (platform) => engine + '/' + platform + '/globals.ts',
)
const frameworkExports = z.record(
  z.string(),
  z.union([z.string(), z.record(z.string(), z.string())]),
)
const nativeConditions = [
  'ios',
  'macos',
  'android',
  'linux',
  'windows',
  'react-native',
  'one-stage',
]

// the framework files each public entry can resolve to on a native platform
function nativeExportTargets(exports: z.infer<typeof frameworkExports>) {
  return Object.entries(exports).flatMap(([subpath, target]) => {
    if (subpath.includes('*')) return []
    if (typeof target === 'string') return [target]
    const native = nativeConditions.flatMap((condition) => target[condition] ?? [])
    return native.length ? native : target.default ? [target.default] : []
  })
}
const sourceExtensions = [
  '.ios.ts',
  '.ios.tsx',
  '.macos.ts',
  '.macos.tsx',
  '.android.ts',
  '.android.tsx',
  '.linux.ts',
  '.linux.tsx',
  '.windows.ts',
  '.windows.tsx',
  '.desktop.ts',
  '.desktop.tsx',
  '.native.ts',
  '.native.tsx',
  '.ios.js',
  '.ios.jsx',
  '.macos.js',
  '.macos.jsx',
  '.linux.js',
  '.linux.jsx',
  '.windows.js',
  '.windows.jsx',
  '.desktop.js',
  '.desktop.jsx',
  '.native.js',
  '.native.jsx',
  '.ts',
  '.tsx',
  '.js',
  '.jsx',
  '.mjs',
  '.cjs',
  '.json',
]
let workspaceResolver: ReturnType<ReturnType<typeof createModuleResolver>> | undefined

async function resolveWorkspace(specifier: string, importer: string) {
  workspaceResolver ??= createModuleResolver()({
    conditionNames: ['source', 'bun', 'node', 'import', 'default'],
    extensions: sourceExtensions,
    mainFields: ['module', 'main'],
  })
  const { path, error } = workspaceResolver(importer, specifier)
  if (!path)
    throw new Error(
      `Native compiler cannot resolve ${specifier} from ${relative(repo, importer)}: ${error}`,
    )
  return realpath(path)
}

async function manifest(directory: string) {
  return JSON.parse(await readFile(join(directory, 'package.json'), 'utf8'))
}

// what ships is compiled: no C, C++, Objective-C, Java, Kotlin or Swift source and no source maps
const sourceFile = /\.(?:c|cc|cpp|cxx|h|hh|hpp|hxx|m|mm|java|kts?|swift|map|zst)$/i
const headerFile = /\.(?:h|hh|hpp|hxx)$/i
// the stock Swift an app's widget and share extensions compile with, public in onejs/one
const extensionSourceDirectories = [
  'packages/one-v3/native/ios-widgets',
  'packages/one-v3/native/apple/ios/ShareTarget',
  'packages/one-v3/native/apple/ios/ShareTargetStore',
]

// an Apple runtime's compile kit is the interface app-owned native modules compile
// against, so its headers ship; implementation source never does
function auditEntries(
  archive: string,
  entries: readonly string[],
  publicSources: ReadonlySet<string> = new Set(),
) {
  const sources = entries.filter(
    (entry) =>
      isEngineSourcePath(entry) ||
      (!publicSources.has(entry) &&
        sourceFile.test(entry) &&
        !(entry.startsWith('package/kit/') && headerFile.test(entry)) &&
        !extensionSourceDirectories.some((directory) =>
          entry.startsWith(`package/${directory}/`),
        )),
  )
  if (sources.length)
    throw new Error(`${archive} ships source: ${sources.slice(0, 20).join(', ')}`)
}

function packPackage(stage: string, output: string) {
  const [packed] = z
    .tuple([
      z.object({ filename: z.string(), files: z.array(z.object({ path: z.string() })) }),
    ])
    .parse(
      JSON.parse(
        execFileSync(
          'npm',
          ['pack', '--ignore-scripts', '--json', '--pack-destination', output],
          { cwd: stage, encoding: 'utf8', maxBuffer: 64 * 1024 * 1024 },
        ),
      ),
    )
  const archive = join(output, packed.filename)
  auditEntries(
    archive,
    packed.files.map(({ path }) => 'package/' + path),
  )
  return archive
}

// a runtime package ships exactly its listed files, so it skips npm's file selection and
// its single-threaded level 9 gzip (86 s for an iOS runtime, against 27 s for Bun's)
async function packRuntime(
  output: string,
  source: string,
  platform: { name: string; os?: string[]; cpu?: string[] },
  files: string[],
  publicSources: readonly string[] = [],
) {
  const { version } = await manifest(join(packages, 'one-v3'))
  const entries = (names: readonly string[]) => names.map((file) => 'package/' + file)
  auditEntries(platform.name, entries(files), new Set(entries(publicSources)))
  await mkdir(output, { recursive: true })
  const stage = await mkdtemp(join(output, '.runtime-'))
  try {
    for (const file of files) {
      await mkdir(dirname(join(stage, 'package', file)), { recursive: true })
      await copyFile(
        join(source, file),
        join(stage, 'package', file),
        constants.COPYFILE_FICLONE,
      )
    }
    await writeFile(
      join(stage, 'package/package.json'),
      JSON.stringify({
        ...platform,
        version,
        private: true,
        exports: { './runtime.json': './runtime.json' },
        files,
      }),
    )
    const archive = join(output, `${nativeArchiveStem(platform.name)}-${version}.tgz`)
    const pigz = Bun.which('pigz')
    if (pigz) {
      const pigzArgs = ['-6']
      const cores = Number(process.env.TM_EXEC_CPU_CORES)
      if (Number.isInteger(cores) && cores > 0) pigzArgs.push('-p', String(cores))
      await new Promise<void>((resolveArchive, rejectArchive) => {
        const tarProc = spawn(
          'tar',
          ['-cf', '-', '--no-xattrs', '-C', stage, 'package'],
          {
            env: { ...process.env, COPYFILE_DISABLE: '1' },
            stdio: ['ignore', 'pipe', 'inherit'],
          },
        )
        const pigzProc = spawn(pigz, pigzArgs, { stdio: ['pipe', 'pipe', 'inherit'] })
        const out = createWriteStream(archive)
        tarProc.stdout.pipe(pigzProc.stdin)
        pigzProc.stdout.pipe(out)
        let failed = false
        let tarDone = false
        let pigzDone = false
        let outDone = false
        const fail = (error: unknown) => {
          if (failed) return
          failed = true
          tarProc.kill()
          pigzProc.kill()
          out.destroy()
          rejectArchive(error)
        }
        const maybeDone = () => {
          if (!failed && tarDone && pigzDone && outDone) resolveArchive()
        }
        tarProc.on('error', fail)
        pigzProc.on('error', fail)
        out.on('error', fail)
        tarProc.on('close', (code) =>
          code === 0
            ? ((tarDone = true), maybeDone())
            : fail(new Error(`tar exited ${code}`)),
        )
        pigzProc.on('close', (code) =>
          code === 0
            ? ((pigzDone = true), maybeDone())
            : fail(new Error(`pigz exited ${code}`)),
        )
        out.on('finish', () => {
          outDone = true
          maybeDone()
        })
      })
    } else {
      const tar = execFileSync(
        'tar',
        ['-cf', '-', '--no-xattrs', '-C', stage, 'package'],
        {
          env: { ...process.env, COPYFILE_DISABLE: '1' },
          maxBuffer: 2 ** 32,
        },
      )
      await writeFile(archive, Bun.gzipSync(tar, { level: 9 }))
    }
    return archive
  } finally {
    await rm(stage, { recursive: true, force: true })
  }
}

function moduleSpecifiers(path: string, source: string) {
  const parsed = parseSync(path, source)
  if (parsed.errors.length)
    throw new Error(path + ': ' + parsed.errors.map(({ message }) => message).join('\n'))
  const specifiers: {
    start: number
    end: number
    value: string
    kind: 'module' | 'path' | 'framework'
  }[] = []
  function record(
    node: { start: number; end: number; value: unknown },
    kind: 'module' | 'path' | 'framework' = 'module',
  ) {
    if (typeof node.value === 'string')
      specifiers.push({ start: node.start, end: node.end, value: node.value, kind })
  }
  new Visitor({
    ImportDeclaration({ source }) {
      record(source)
    },
    ExportNamedDeclaration({ source }) {
      if (source) record(source)
    },
    ExportAllDeclaration({ source }) {
      record(source)
    },
    ImportExpression({ source }) {
      if (source.type === 'Literal') record(source)
    },
    NewExpression({ callee, arguments: [specifier, from] }) {
      if (
        callee.type === 'Identifier' &&
        callee.name === 'URL' &&
        specifier?.type === 'Literal' &&
        typeof specifier.value === 'string' &&
        /^\.\.?\//.test(specifier.value) &&
        scriptPattern.test(specifier.value) &&
        from?.type === 'MemberExpression' &&
        !from.computed &&
        from.object.type === 'MetaProperty' &&
        from.object.meta.name === 'import' &&
        from.property.type === 'Identifier' &&
        from.property.name === 'url'
      )
        record(specifier, 'path')
    },
    CallExpression({ callee, arguments: [specifier, from] }) {
      if (specifier?.type !== 'Literal') return
      if (callee.type === 'Identifier' && callee.name === 'require') record(specifier)
      // a repo-relative path handed to the framework-files seam
      else if (
        callee.type === 'Identifier' &&
        (callee.name === 'frameworkFile' || callee.name === 'frameworkModule')
      )
        record(specifier, 'framework')
      else if (
        callee.type === 'MemberExpression' &&
        !callee.computed &&
        callee.object.type === 'Identifier' &&
        callee.object.name === 'Bun' &&
        callee.property.type === 'Identifier' &&
        callee.property.name === 'resolveSync' &&
        from?.type === 'MemberExpression' &&
        !from.computed &&
        from.object.type === 'MetaProperty' &&
        from.object.meta.name === 'import' &&
        from.property.type === 'Identifier' &&
        (from.property.name === 'dir' || from.property.name === 'dirname')
      )
        record(specifier, 'path')
    },
  }).visit(parsed.program)
  return specifiers
}

// a directory handed to the seam is a place the toolchain reads from, not a module
// a seam path the compiler bundles: a module, not a directory or a resource such as a
// Swift or C source the toolchain hands to another compiler
function isFrameworkInput(path: string) {
  const stat = statSync(path, { throwIfNoEntry: false })
  if (stat?.isDirectory()) return false
  return !stat?.isFile() || /\.(?:[cm]?[jt]sx?|json|css)$/.test(path)
}

function isImportMeta(node: Argument, names: readonly string[]) {
  return (
    node.type === 'MemberExpression' &&
    !node.computed &&
    node.object.type === 'MetaProperty' &&
    node.property.type === 'Identifier' &&
    names.includes(node.property.name)
  )
}

// the bundled compiler finds the app inputs it hands the app bundler where its sources
// found them, below the package root; returns the rewritten source and those inputs
function locateFromPackage(
  path: string,
  source: string,
  vendor: (specifier: string) => string,
) {
  const parsed = parseSync(path, source)
  if (parsed.errors.length)
    throw new Error(path + ': ' + parsed.errors.map(({ message }) => message).join('\n'))
  const file = relative(repo, path)
  const code = new SourceEdits(source)
  const pathInputs = new Map(
    moduleSpecifiers(path, source).flatMap<[number, string]>(({ start, value, kind }) =>
      kind === 'path'
        ? [[start, resolve(dirname(path), value)]]
        : kind === 'framework' && isFrameworkInput(join(repo, value))
          ? [[start, join(repo, value)]]
          : [],
    ),
  )
  const inputs = [...pathInputs.values()]
  new Visitor({
    MemberExpression(node) {
      if (isImportMeta(node, ['dir', 'dirname']))
        code.overwrite(
          node.start,
          node.end,
          `nativeCompilerPath(${JSON.stringify(dirname(file))})`,
        )
    },
    NewExpression({ callee, arguments: [specifier, from] }) {
      if (
        callee.type === 'Identifier' &&
        callee.name === 'URL' &&
        from &&
        isImportMeta(from, ['url'])
      ) {
        const target = specifier && pathInputs.get(specifier.start)
        if (specifier && target) {
          const url = `nativeCompilerURL(${JSON.stringify(relative(repo, target))})`
          code.overwrite(specifier.start, from.end, url)
        } else {
          code.overwrite(
            from.start,
            from.end,
            `nativeCompilerURL(${JSON.stringify(file)})`,
          )
        }
      }
    },
    CallExpression({ callee, arguments: [from, ...parts] }) {
      if (
        callee.type === 'Identifier' &&
        callee.name === 'createRequire' &&
        from &&
        isImportMeta(from, ['url'])
      )
        code.overwrite(from.start, from.end, `nativeCompilerURL(${JSON.stringify(file)})`)
      else if (
        callee.type === 'MemberExpression' &&
        !callee.computed &&
        callee.property.type === 'Identifier' &&
        callee.property.name === 'resolve' &&
        callee.object.type === 'CallExpression' &&
        callee.object.callee.type === 'Identifier' &&
        callee.object.callee.name === 'createRequire' &&
        from?.type === 'Literal' &&
        typeof from.value === 'string' &&
        vendorAssets.has(from.value)
      )
        code.overwrite(
          from.start,
          from.end,
          `nativeCompilerPath(${JSON.stringify(join('dist', vendor(from.value)))})`,
        )
      else if (
        callee.type === 'Identifier' &&
        (callee.name === 'resolve' || callee.name === 'join') &&
        from &&
        isImportMeta(from, ['dir', 'dirname']) &&
        parts.length &&
        parts.every((part) => part.type === 'Literal' && typeof part.value === 'string')
      )
        inputs.push(
          resolve(
            dirname(path),
            ...parts.map((part) => (part.type === 'Literal' ? String(part.value) : '')),
          ),
        )
    },
  }).visit(parsed.program)
  return { contents: code.toString(), inputs }
}

const loaders: Record<string, Loader> = {
  '.ts': 'ts',
  '.mts': 'ts',
  '.cts': 'ts',
  '.tsx': 'tsx',
  '.js': 'js',
  '.mjs': 'js',
  '.cjs': 'js',
  '.jsx': 'jsx',
}

// bundles the compiler itself; its workspace sources never ship as files
async function bundleCompiler(
  stage: string,
  workspace: ReadonlyMap<string, string>,
  pin: (name: string, importer: string) => Promise<void>,
  vendor: (specifier: string) => string,
) {
  const inputs: string[] = []
  const locator = join(import.meta.dir, 'native-compiler-root.ts')
  await build({
    absWorkingDir: repo,
    entryPoints: [
      { in: cli, out: 'one-native' },
      { in: join(repo, engine, 'apple/dev.ts'), out: 'native-dev' },
      { in: headlessIOS, out: 'headless-ios' },
      { in: iosRelease, out: 'ios-release' },
      { in: iosDevice, out: 'ios-device' },
      { in: androidCli, out: 'one-android' },
      { in: linuxCli, out: 'one-linux' },
      { in: windowsCli, out: 'one-windows' },
    ],
    outdir: join(stage, 'dist'),
    bundle: true,
    splitting: true,
    format: 'esm',
    platform: 'node',
    target: 'esnext',
    minify: true,
    legalComments: 'none',
    sourcemap: false,
    inject: [locator],
    logLevel: 'error',
    plugins: [
      {
        name: 'native-compiler',
        setup(compiler) {
          compiler.onResolve({ filter: /^[^./]/ }, async ({ path, importer }) => {
            if (path === 'bun' || isBuiltin(path)) return { external: true }
            const parts = path.split('/')
            const name = parts.slice(0, path.startsWith('@') ? 2 : 1).join('/')
            if (workspace.has(name))
              return { path: await resolveWorkspace(path, importer) }
            if (installedDependencies.has(name)) {
              await pin(name, importer)
              return { external: true }
            }
            if (appDependencies.test(name))
              throw new Error(
                `App dependency ${path} imported by ${relative(repo, importer)}`,
              )
            return { path: './' + vendor(path), external: true }
          })
          compiler.onLoad({ filter: scriptPattern }, async ({ path }) => {
            if (path === locator || path.includes('/node_modules/')) return
            // the packed compiler answers framework paths from its own layout,
            // where engine sources are relocated app inputs
            if (path === frameworkFiles)
              return {
                contents: `export function frameworkFile(path) { return nativeCompilerPath(path) }
export function frameworkModule(path) { return Bun.resolveSync(nativeCompilerPath(path), '/').replaceAll('\\\\', '/') }`,
                loader: 'js',
              }
            const source = await readFile(path, 'utf8')
            const loader = loaders[extname(path)]
            if (!loader) throw new Error('Native compiler cannot bundle ' + path)
            if (
              !source.includes('import.meta') &&
              !/\bframework(?:File|Module)\(/.test(source)
            )
              return { contents: source, loader }
            const located = locateFromPackage(path, source, vendor)
            inputs.push(...located.inputs)
            return { contents: located.contents, loader }
          })
        },
      },
    ],
  })
  return inputs
}

const iosSdkFacades = 'packages/one-v3/native/apple/sdk/dist/esm/ios'

export async function packNativeToolchain(
  output: string,
  sdkFrameworks: readonly string[] = typedSdkFrameworks('ios'),
) {
  const { buildReactNativePressability } =
    await import('../../build/react-native-pressability')
  await buildReactNativePressability()
  await mkdir(output, { recursive: true })
  const stage = await mkdtemp(join(output, '.native-compiler-'))
  try {
    return await assembleCompilerPackage(output, stage, sdkFrameworks)
  } finally {
    await rm(stage, { recursive: true, force: true })
  }
}

async function assembleCompilerPackage(
  output: string,
  stage: string,
  sdkFrameworks: readonly string[],
) {
  const workspace = new Map<string, string>()
  for (const name of await readdir(packages)) {
    const directory = join(packages, name)
    if (!existsSync(join(directory, 'package.json'))) continue
    const value = await manifest(directory)
    workspace.set(value.name, directory)
  }
  const framework = await manifest(join(packages, 'one-v3'))
  const root = await manifest(repo)
  const required = new Map<string, string>()
  const optional = new Map<string, string>()
  const vendors = new Set<string>()
  const seen = new Set<string>()
  const queue: string[] = []
  const searched = new Set<string>()
  const published = new Map<string, Record<string, string>>()

  function add(path: string) {
    if (
      seen.has(path) ||
      !path.startsWith(repo + '/') ||
      path.startsWith(join(repo, 'node_modules/')) ||
      path.startsWith(join(repo, oxcVendorPath) + '/')
    )
      return
    if (path.endsWith('.d.ts')) return
    if (!/\.(?:[cm]?[jt]sx?|json|css)$/.test(path))
      throw new Error('Native compiler cannot pack ' + relative(repo, path))
    seen.add(path)
    queue.push(path)
  }
  function candidates(path: string) {
    if (searched.has(path)) return
    searched.add(path)
    const stat = statSync(path, { throwIfNoEntry: false })
    if (stat?.isFile()) add(path)
    const stem = path.replace(/\.[jt]sx?$/, '')
    for (const file of [
      ...sourceExtensions.map((ext) => stem + ext),
      ...(stat?.isDirectory()
        ? sourceExtensions.map((ext) => join(path, 'index' + ext))
        : []),
    ]) {
      if (statSync(file, { throwIfNoEntry: false })?.isFile()) add(file)
    }
  }
  async function addFiles(directory: string, glob: string) {
    for await (const name of new Bun.Glob(glob).scan({
      cwd: join(repo, directory),
      onlyFiles: true,
    }))
      add(join(repo, directory, name))
  }
  async function pin(name: string, importer: string, into = required) {
    if (into.has(name) || name === 'react' || name === 'react-dom') return
    const require = createRequire(importer)
    const installed = require.resolve
      .paths(name)
      ?.map((dir) => join(dir, name, 'package.json'))
      .find(existsSync)
    if (!installed)
      throw new Error(
        `Native compiler dependency ${name} is missing for ${relative(repo, importer)}`,
      )
    const { version } = JSON.parse(await readFile(installed, 'utf8'))
    if (typeof version !== 'string')
      throw new Error('Missing native compiler pin: ' + name)
    into.set(name, version)
  }
  function vendor(specifier: string) {
    vendors.add(specifier)
    return join(
      vendorDirectory,
      vendorAssets.has(specifier) ? specifier : specifier + '.mjs',
    )
  }
  async function resolveSpecifier(path: string, specifier: string) {
    if (specifier === 'bun' || isBuiltin(specifier)) return specifier
    const importer = packedCompilerPath(relative(repo, path))
    if (specifier.startsWith('.') || isAbsolute(specifier)) {
      const target = resolve(dirname(path), specifier)
      if (!/\/vendor\/canvaskit-[\w-]+\.mjs$/.test(target)) candidates(target)
      if (
        isEngineSourcePath(relative(repo, path)) ||
        isEngineSourcePath(relative(repo, target))
      )
        return inputSpecifier(importer, packedCompilerPath(relative(repo, target)))
      return specifier
    }
    const parts = specifier.split('/')
    const count = specifier.startsWith('@') ? 2 : 1
    const name = parts.slice(0, count).join('/')
    if (
      name === 'one' ||
      name === '@one/internal' ||
      specifier.startsWith('@peach-internal/') ||
      specifier.startsWith('peach-engine/engine/')
    )
      return specifier
    const directory = workspace.get(name)
    if (directory) {
      const target = await resolveWorkspace(specifier, path)
      candidates(target)
      // name the file as a relative import would: by its stem, which the app
      // bundler resolves the same way
      const extensionless = target.replace(/\.[cm]?[jt]sx?$/, '')
      const base = basename(extensionless) + '.'
      const stem = readdirSync(dirname(target)).some(
        (file) => file.startsWith(base) && join(dirname(target), file) !== target,
      )
        ? target
        : extensionless
      const packedStem = packedCompilerPath(relative(repo, stem))
      // engine inputs are relocated and always reached by relative path
      if (isEngineSourcePath(relative(repo, target)))
        return inputSpecifier(importer, packedStem)
      const packedTarget = packedCompilerPath(relative(repo, target))
      const subpath = count === parts.length ? '.' : './' + parts.slice(count).join('/')
      let entries = published.get(directory)
      if (!entries) published.set(directory, (entries = {}))
      entries[subpath] = inputSpecifier(
        packedCompilerPath(relative(repo, join(directory, 'package.json'))),
        packedTarget,
      )
      return inputSpecifier(importer, packedStem)
    }
    if (installedDependencies.has(name)) {
      await pin(name, path)
      return specifier
    }
    if (appDependencies.test(name)) return specifier
    return inputSpecifier(importer, join('dist', vendor(specifier)))
  }

  function inputSpecifier(importer: string, target: string) {
    const local = relative(dirname(importer), target)
    return local.startsWith('.') ? local : './' + local
  }

  // resources the compiler reads by path (headers, Swift) are not app inputs
  for (const input of await bundleCompiler(stage, workspace, pin, vendor))
    if (!extname(input) || /\.(?:[cm]?[jt]sx?|json)$/.test(input)) candidates(input)
  for (const file of [
    'packages/one-native-engine/src/runtime.ts',
    'packages/one-v3/src/app/app.android.ts',
    'packages/one-v3/src/app/app.ui.android.ts',
    'packages/one-v3/src/router/androidUIEntry.tsx',
    'packages/one-v3/src/router/nativeEntry.android.tsx',
    'packages/one-v3/src/app/app.linux.native.ts',
    'packages/one-v3/src/app/app.ui.linux.ts',
    'packages/one-v3/src/router/linuxUIEntry.tsx',
    'packages/one-v3/src/router/nativeEntry.linux.tsx',
    'packages/one-v3/src/app/app.ui.windows.ts',
    'packages/one-v3/src/router/windowsEntry.tsx',
    'packages/one-runtime/src/android/native-source-driver.ts',
    engine + '/android/compose-image-source.ts',
    engine + '/android/kotlin-source-view.tsx',
    engine + '/android/react-native.ts',
    engine + '/android/ui-codegen.ts',
    'packages/one-v3/src/app/app.macos.native.ts',
    'packages/one-v3/src/app/app.ui.macos.ts',
    'packages/one-v3/src/jsx-runtime.ts',
    'packages/one-v3/src/jsx-dev-runtime.ts',
    'packages/one-v3/src/router/nativeHost.native.tsx',
    'packages/one-v3/src/devMenu/DevMenuOverlay.ios.tsx',
    'packages/one-v3/src/router/mobileAppearance.css',
    'packages/one-v3/src/router/appleUIEntry.native.tsx',
    'packages/one-v3/src/router/nativeOwnedEntry.tsx',
    'packages/one-v3/src/router/macUIEntry.native.tsx',
    'packages/one-v3/src/router/nativeEntry.native.tsx',
    'packages/one-v3/src/platform/ios-link-set.json',
    'packages/one-v3/src/platform/storage/index.native.ts',
    'packages/one-runtime/src/ios/stack-header-contexts.ts',
    'packages/one-runtime/src/one/native-stylesheets.tsx',
    'packages/one-runtime/src/web/react-dom.ts',
    engine + '/web/stylesheet-assets.ts',
    engine + '/native/desktop-keyboard.ts',
    engine + '/macos/layout.tsx',
  ])
    add(join(repo, file))
  const androidSdkModules = 'packages/one-v3/native/android/sdk/modules'
  const linuxGIModules = 'packages/one-v3/native/linux/gir/modules'
  for (const framework of sdkFrameworks) {
    add(join(repo, iosSdkFacades, framework + '.mjs'))
    const directory = iosSdkFacades + '/' + framework
    if (existsSync(join(repo, directory))) await addFiles(directory, '**/*.mjs')
  }

  // every Android SDK package and GNOME namespace resolves at runtime, so all of them ship
  await addFiles(androidSdkModules, '*.mjs')
  await addFiles(linuxGIModules, '*.mjs')
  await addFiles(engine + '/react-native', '**/*.{ts,tsx}')
  // the library adapters a react native app's imports resolve to (hostPackages)
  await addFiles('packages/one-runtime/src/react-native', '**/*.{ts,tsx}')
  await addFiles(engine + '/ios', '{native-*,swift-ui-codegen,uikit-*}.{ts,tsx}')
  await addFiles('packages/one-v3/src/platform', '**/*.{ts,tsx}')
  await addFiles('packages/one-v3/src/router', '*.plain.ios.{ts,tsx}')
  await addFiles('packages/one-v3/src/keyboard', '**/*.{ts,tsx}')
  await addFiles('packages/one-v3/src/ui', '**/*.{ts,tsx}')
  await addFiles('packages/one-v3/src/subpaths', '*.ts')
  // an app may import any public framework entry
  for (const target of nativeExportTargets(frameworkExports.parse(framework.exports)))
    candidates(join(packages, 'one-v3', target))

  const facadeRoot = join(repo, iosSdkFacades) + '/'
  const androidModuleRoot = join(repo, androidSdkModules) + '/'
  const linuxModuleRoot = join(repo, linuxGIModules) + '/'
  const frameworkSourceRoot = join(repo, 'packages/one-v3/src') + '/'
  const delivered = new Map<string, string>()
  async function compileInput(path: string) {
    const sourcePath = relative(repo, path)
    const destination = packedCompilerPath(sourcePath)
    const out = join(stage, destination)
    const previous = delivered.get(out)
    if (previous)
      throw new Error(`Native compiler inputs collide: ${previous}, ${sourcePath}`)
    delivered.set(out, sourcePath)
    await mkdir(dirname(out), { recursive: true })
    if (
      !scriptPattern.test(path) ||
      path.startsWith(facadeRoot) ||
      path.startsWith(androidModuleRoot) ||
      path.startsWith(linuxModuleRoot)
    ) {
      await copyFile(path, out)
      return
    }
    const extension = extname(path)
    const original = await readFile(path, 'utf8')
    // minifying renames the seam's imports, so read its paths from the source
    for (const { value, kind } of moduleSpecifiers(path, original))
      if (kind === 'framework' && isFrameworkInput(join(repo, value)))
        candidates(join(repo, value))
    const { code } = await transform(original, {
      sourcefile: sourcePath,
      loader:
        extension === '.tsx'
          ? 'tsx'
          : extension === '.jsx'
            ? 'jsx'
            : extension.endsWith('ts')
              ? 'ts'
              : 'js',
      jsx: 'automatic',
      // sdk reachability reads the framework's forwarded callback names. syntax minifying
      // folds super() into a comma expression, where bun's class field lowering for react
      // native apps (useDefineForClassFields off) initializes fields before super().
      minifyIdentifiers: !path.startsWith(frameworkSourceRoot),
      minifyWhitespace: true,
      sourcemap: false,
      legalComments: isEngineSourcePath(sourcePath) ? 'none' : 'inline',
    })
    // preserve literal require calls for the app graph to discover and relocate
    const source = new SourceEdits(code)
    for (const { start, end, value, kind } of moduleSpecifiers(path, code)) {
      if (kind === 'framework') continue
      const rewritten = await resolveSpecifier(path, value)
      if (rewritten !== value) source.overwrite(start, end, JSON.stringify(rewritten))
    }
    const contents = source.toString()
    if (isEngineSourcePath(sourcePath))
      assertJavaScriptSourceProtection(destination, contents)
    await writeFile(out, contents)
  }
  for (let index = 0; index < queue.length;) {
    const batch = queue.slice(index, index + 32)
    await Promise.all(batch.map(compileInput))
    index += batch.length
  }

  const vendorOutput = join(stage, 'dist', vendorDirectory)
  const packagedAssets = []
  for (const specifier of vendorAssets) {
    if (!vendors.delete(specifier)) continue
    const source = createRequire(import.meta.url).resolve(specifier)
    const target = join(vendorOutput, specifier)
    await mkdir(dirname(target), { recursive: true })
    if (extname(target) === '.wasm') {
      const bytes = await readFile(source)
      const sections = [bytes.subarray(0, 8)]
      for (const { id, offset, start, end } of wasmSections(bytes)) {
        if (id === 0) continue
        if (id === 11) {
          // rust panic locations reference the original byte offsets and lengths.
          const paths = bytes
            .toString('latin1', start, end)
            .matchAll(/\/home\/runner\/\.cargo\/[\w./+-]+?\.rs/g)
          for (const path of paths) {
            const at = start + path.index!
            bytes.fill(0x20, at, at + path[0].length)
          }
        }
        sections.push(bytes.subarray(offset, end))
      }
      const wasm = Buffer.concat(sections)
      assertWasmSourceProtection(specifier, wasm)
      assertWasmCustomSections(specifier, wasm)
      await writeFile(target, wasm)
    } else await copyFile(source, target)
    packagedAssets.push(relative(repo, source))
  }
  const bundled = await build({
    absWorkingDir: repo,
    entryPoints: [...vendors].sort().map((specifier) => ({
      in: specifier === 'css-tree' ? './' + cssTreeEntry : specifier,
      out: specifier,
    })),
    outdir: vendorOutput,
    outExtension: { '.js': '.mjs' },
    bundle: true,
    splitting: true,
    format: 'esm',
    platform: 'neutral',
    mainFields: ['browser', 'module', 'main'],
    target: 'esnext',
    external: builtinModules.flatMap((name) => [name, `node:${name}`]),
    minify: true,
    legalComments: 'none',
    metafile: true,
    plugins: [cssPropertyTypes(join(repo, cssTreeEntry))],
  })
  await copyVendorLicenses(repo, join(vendorOutput, 'licenses'), [
    ...packagedAssets,
    ...Object.keys(bundled.metafile.inputs),
  ])

  // the AoT emitter inserts each host prelude before the app graph
  const preludes = await build({
    absWorkingDir: repo,
    entryPoints: hostPreludes.map((file) => ({
      in: file,
      out: packedCompilerPath(file).slice(0, -'.js'.length),
    })),
    outdir: stage,
    write: false,
    bundle: true,
    format: 'esm',
    target: 'esnext',
    minify: true,
    legalComments: 'none',
  })
  for (const file of preludes.outputFiles) {
    assertJavaScriptSourceProtection(relative(stage, file.path), file.text)
    await mkdir(dirname(file.path), { recursive: true })
    await writeFile(file.path, file.contents)
  }

  for (const [directory, exports] of published) {
    const { name, imports } = await manifest(directory)
    await writeFile(
      join(stage, packedCompilerPath(relative(repo, directory) + '/'), 'package.json'),
      JSON.stringify({
        name,
        type: 'module',
        exports: Object.fromEntries(
          Object.entries(exports).sort(([a], [b]) => a.localeCompare(b)),
        ),
        imports,
      }),
    )
  }
  for (const asset of [
    engine + '/android/peach-host.pro',
    // the Gradle templates an installed build compiles app Kotlin with
    engine + '/android/native-sources/settings.gradle',
    engine + '/android/native-sources/app.gradle',
    engine + '/android/services/build.gradle',
    engine + '/android/services/gradle.properties',
    engine + '/native/nitro-0.37.1-promise-receiver.patch',
    engine + '/macos/One.entitlements',
    'packages/one-v3/native/apple/sdk-generation.json',
    'packages/one-v3/src/build/one-icon.png',
    ...extensionSourceDirectories.flatMap((directory) =>
      readdirSync(join(repo, directory))
        .filter((file) => file.endsWith('.swift'))
        .map((file) => directory + '/' + file),
    ),
    'packages/one-v3/package.json',
  ]) {
    const file = join(stage, packedCompilerPath(asset))
    await mkdir(dirname(file), { recursive: true })
    if (asset.endsWith('/package.json')) {
      await writeFile(
        file,
        JSON.stringify({
          name: framework.name,
          sideEffects: framework.sideEffects,
          exports: framework.exports,
        }),
      )
    } else await copyFile(join(repo, asset), file)
  }
  // sdk selection reads member types, never the doc comments that are half of each file
  const sdkTypes = 'packages/one-v3/native/apple/sdk/ios-types'
  await mkdir(join(stage, sdkTypes), { recursive: true })
  for (const framework of sdkFrameworks) {
    const types = await readFile(join(repo, sdkTypes, framework + '.d.ts'), 'utf8')
    await writeFile(
      join(stage, sdkTypes, framework + '.d.ts'),
      types.replace(/^[ \t]*\/\*\*[\s\S]*?\*\/\n/gm, ''),
    )
  }
  await cp(
    join(repo, 'packages/one-native-engine/typed'),
    join(stage, 'packages/one-native-engine/typed'),
    { recursive: true },
  )
  // the project installs it to use iOS developer tools
  await pin('react-devtools-core', join(repo, engine, 'ios/dev-server.ts'), optional)
  await writeFile(
    join(stage, 'package.json'),
    JSON.stringify({
      name: '@one/native-compiler',
      version: framework.version,
      private: true,
      type: 'module',
      exports: {
        './apple': './bin/one-native.js',
        './dev': './dist/native-dev.js',
        './android': './bin/one-android.js',
        './linux': './bin/one-linux.js',
        './windows': './bin/one-windows.js',
      },
      bin: { 'one-native': './bin/one-native.js' },
      peerDependencies: {
        react: root.catalog.react,
        'react-dom': root.catalog['react-dom'],
        ...Object.fromEntries(optional),
      },
      peerDependenciesMeta: Object.fromEntries(
        [...optional.keys()].map((name) => [name, { optional: true }]),
      ),
      dependencies: Object.fromEntries(
        [...required].sort(([a], [b]) => a.localeCompare(b)),
      ),
    }),
  )
  await packOxc(repo, stage)
  await mkdir(join(stage, 'bin'))
  await writeFile(
    join(stage, 'bin/one-native.js'),
    `#!/usr/bin/env bun
import { execFileSync } from "node:child_process"
import { buildInstalledAppleApp, publishInstalledAppleUpdate } from "../dist/one-native.js"
export function releaseAppleApp(args) {
  execFileSync(process.execPath, [import.meta.dirname + "/../dist/ios-release.js", ...args], { stdio: "inherit" })
}
export async function deployAppleApp(app, bundleId, device) {
  return (await import("../dist/ios-device.js")).deployIOSApp(app, bundleId, device)
}
export async function prepareHeadlessIOS(root, runtime) {
  return (await import("../dist/headless-ios.js")).prepareHeadlessIOS(root, runtime)
}
export function buildAppleApp(args) {
  return buildInstalledAppleApp(import.meta.dirname + "/..", args)
}
export function publishAppleUpdate(args) {
  return publishInstalledAppleUpdate(args)
}
if (import.meta.main) await buildAppleApp(process.argv.slice(2))
`,
    { mode: 0o755 },
  )
  await writeFile(
    join(stage, 'bin/one-android.js'),
    `#!/usr/bin/env bun
import { buildInstalledAndroidApp } from "../dist/one-android.js"
export function buildAndroidApp(args) {
  return buildInstalledAndroidApp(import.meta.dirname + "/..", args)
}
if (import.meta.main) console.log((await buildAndroidApp(process.argv.slice(2))).appPath)
`,
    { mode: 0o755 },
  )
  await writeFile(
    join(stage, 'bin/one-linux.js'),
    `#!/usr/bin/env bun
import { buildInstalledLinuxApp } from "../dist/one-linux.js"
export function buildLinuxApp(args) {
  return buildInstalledLinuxApp(import.meta.dirname + "/..", args)
}
if (import.meta.main) console.log(await buildLinuxApp(process.argv.slice(2)))
`,
    { mode: 0o755 },
  )
  const windowsEntry = `import { buildInstalledWindowsApp } from "../dist/one-windows.js"
export function buildWindowsApp(args) { return buildInstalledWindowsApp(import.meta.dirname + "/..", args) }
if (import.meta.main) console.log(await buildWindowsApp(process.argv.slice(2)))
`
  assertJavaScriptSourceProtection('bin/one-windows.js', windowsEntry)
  await writeFile(join(stage, 'bin/one-windows.js'), windowsEntry)
  // a Mac runs the Android compiler in a Linux VM; releases pack this package on a Mac
  if (process.platform === 'darwin') {
    compileLinuxVMLauncher(join(stage, 'bin/one-linux-vm'))
  }
  const abi = readCoreABI(join(repo, 'packages/peach-engine/native/core/peach_core.h'))
  await writeFile(join(stage, 'core-abi-version'), abi + '\n')
  return packPackage(stage, output)
}

function runtimePackageName(
  manifest:
    | ReturnType<typeof androidRuntimeManifest>
    | ReturnType<typeof appleRuntimeManifest>,
) {
  const slice =
    'sdk' in manifest
      ? manifest.sdk + '-' + manifest.arch
      : nativeTargetSlices[manifest.target]
  return oneRuntimePackageName(slice, manifest.features.includes('reactNative'))
}

export async function packAndroidRuntime(output: string, path: string) {
  const manifest = androidRuntimeManifest(path)
  const files = ['runtime.json', ...manifest.files.map(({ name }) => name)]
  for (const file of files.filter((name) => /\.(?:aar|jar)$/.test(name)))
    auditEntries(
      file,
      execFileSync('unzip', ['-Z1', join(path, file)], {
        encoding: 'utf8',
        maxBuffer: 64 * 1024 * 1024,
      }).split('\n'),
    )
  return packRuntime(output, path, { name: runtimePackageName(manifest) }, files)
}

export async function packNative(
  output: string,
  slicePaths: readonly string[],
  androidSlicePaths: readonly string[] = [],
  linuxSlicePaths: readonly string[] = [],
  windowsSlicePath?: string,
) {
  const slices = slicePaths.map((path) => ({
    path,
    manifest: appleRuntimeManifest(path),
  }))
  if (
    new Set(slices.map(({ manifest }) => runtimePackageName(manifest))).size !==
    slices.length
  )
    throw new Error('Provide one Apple runtime slice per SDK')
  const androidSlices = androidSlicePaths.map((path) => ({
    path,
    manifest: androidRuntimeManifest(path),
  }))
  if (
    new Set(androidSlices.map(({ manifest }) => runtimePackageName(manifest))).size !==
    androidSlices.length
  )
    throw new Error('Provide one Android runtime slice per target')
  const linuxSlices = linuxSlicePaths.map((path) => ({
    path,
    manifest: linuxRuntimeManifest(path),
  }))
  if (
    new Set(linuxSlices.map(({ manifest }) => manifest.arch)).size !== linuxSlices.length
  )
    throw new Error('Provide one Linux runtime slice per architecture')
  const compiler = await packNativeToolchain(output)
  const runtimes: string[] = []
  for (const { path } of slices) runtimes.push(await packAppleRuntime(output, path))
  for (const { path } of androidSlices)
    runtimes.push(await packAndroidRuntime(output, path))
  for (const { path } of linuxSlices) runtimes.push(await packLinuxRuntime(output, path))
  if (windowsSlicePath) runtimes.push(await packWindowsRuntime(output, windowsSlicePath))
  return [compiler, ...runtimes]
}

export async function packWindowsRuntime(output: string, path: string) {
  const { files } = await verifyWindowsRuntime(
    path,
    readCoreABI(join(repo, 'packages/peach-engine/native/core/peach_core.h')),
  )
  return packRuntime(
    output,
    path,
    { name: windowsRuntimePackage, os: ['win32'], cpu: ['x64'] },
    ['runtime.json', ...files],
  )
}

// the section table of a 64-bit little-endian ELF file
function elfSections(path: string) {
  const bytes = readFileSync(path)
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  if (bytes.readUInt32BE(0) !== 0x7f454c46 || bytes[4] !== 2 || bytes[5] !== 1)
    throw new Error(path + ' is not a 64-bit little-endian ELF file')
  const offset = Number(view.getBigUint64(0x28, true))
  const size = view.getUint16(0x3a, true)
  const header = (index: number) => offset + index * size
  const names = Number(view.getBigUint64(header(view.getUint16(0x3e, true)) + 0x18, true))
  return Array.from({ length: view.getUint16(0x3c, true) }, (_, index) => {
    const start = names + view.getUint32(header(index), true)
    return {
      name: bytes.toString('latin1', start, bytes.indexOf(0, start)),
      contents: bytes.subarray(
        Number(view.getBigUint64(header(index) + 0x18, true)),
        Number(view.getBigUint64(header(index) + 0x18, true)) +
          Number(view.getBigUint64(header(index) + 0x20, true)),
      ),
    }
  })
}

// the addon ships without symbols; the host's own script is protected JavaScript
// (its symbol table is the upstream Bun template's)
function auditLinuxRuntime(path: string) {
  const symbols = elfSections(join(path, 'peach-linux.node')).filter(({ name }) =>
    /^\.(?:symtab|debug_)/.test(name),
  )
  if (symbols.length)
    throw new Error(
      `peach-linux.node ships ${symbols.map(({ name }) => name).join(', ')}`,
    )
  const embedded = elfSections(join(path, 'one-linux-host')).find(
    ({ name }) => name === '.bun',
  )
  const text = embedded?.contents.toString('latin1') ?? ''
  const pragma = '// @bun\n'
  const start = text.indexOf(pragma)
  if (start < 0) throw new Error('one-linux-host embeds no host script')
  const failures = javaScriptSourceProtectionFailures(
    text.slice(start + pragma.length, text.indexOf('\0', start)),
  )
  if (failures.length) throw new Error('one-linux-host script: ' + failures.join(', '))
}

export async function packLinuxRuntime(output: string, path: string) {
  const runtime = verifyLinuxRuntime(
    path,
    readCoreABI(join(repo, 'packages/peach-engine/native/core/peach_core.h')),
  )
  if (runtime.arch !== 'x64')
    throw new Error('The One Linux release requires a Linux x86_64 slice')
  auditLinuxRuntime(path)
  return packRuntime(
    output,
    path,
    { name: linuxRuntimePackageName(runtime.arch), os: ['linux'], cpu: [runtime.arch] },
    ['runtime.json', ...runtime.files.map(({ name }) => name)],
  )
}

// an Apple runtime ships Swift generated for Apple's SDK, for installed builds to compile.
// each compressed file must hold only what this commit's public generator wrote
function publicSDKSources(
  path: string,
  runtime: ReturnType<typeof appleRuntimeManifest>,
) {
  const fileName = ({ file }: { file: number }) => {
    const name = runtime.files[file]?.name
    if (!name) throw new Error('Invalid One runtime file reference')
    return name
  }
  const revision = sdkGeneratorRevision()
  const sources = Object.entries(runtime.sdkSources).map(([framework, reference]) => {
    const name = fileName(reference)
    const source = readSDKSourceFile(join(path, name))
    if (
      source.generator !== sdkGeneratorDirectory ||
      source.revision !== revision ||
      source.parts.some(
        (part) =>
          part.framework !== framework || !part.name.startsWith(`OneSDK_${framework}_`),
      )
    )
      throw new Error(`${name} does not come from ${sdkGeneratorDirectory}`)
    return name
  })
  const runtimeName = fileName(runtime.sdkRuntimeSource)
  if (
    readSDKRuntimeSource(join(path, runtimeName)) !==
    readFileSync(join(repo, sdkRuntimeFile), 'utf8')
  )
    throw new Error(`${runtimeName} differs from ${sdkRuntimeFile}`)
  return [...sources, runtimeName]
}

export async function packAppleRuntime(output: string, path: string) {
  const runtime = appleRuntimeManifest(path)
  return packRuntime(
    output,
    path,
    {
      name: runtimePackageName(runtime),
      os: ['darwin'],
      cpu: [runtime.arch],
    },
    [
      'runtime.json',
      ...runtime.files.map(({ name }) => name),
      ...(runtime.compileKit?.files.map((file) => join('kit', file.path)) ?? []),
    ],
    publicSDKSources(path, runtime),
  )
}

if (import.meta.main) {
  const { positionals, values } = parseArgs({
    allowPositionals: true,
    options: {
      slice: { type: 'string', multiple: true, default: [] },
      'android-slice': { type: 'string', multiple: true, default: [] },
      'linux-slice': { type: 'string', multiple: true, default: [] },
      'windows-slice': { type: 'string' },
    },
  })
  const [output] = positionals
  if (!output || positionals.length !== 1)
    throw new Error(
      'usage: bun pack-native.ts <output directory> [--slice <directory> ...] [--android-slice <directory> ...] [--linux-slice <directory> ...] [--windows-slice <directory>]',
    )
  await enterOneBun()
  for (const artifact of await packNative(
    resolve(output),
    values.slice,
    values['android-slice'],
    values['linux-slice'],
    values['windows-slice'],
  ))
    console.log(artifact)
}
