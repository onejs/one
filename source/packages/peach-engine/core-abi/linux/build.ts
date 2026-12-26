import { execFileSync } from 'node:child_process'
import { copyFileSync, mkdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { readCoreABI } from '../apple/runtime'
import { parseSanitize } from '../build/cpp-checks'
import { nativeSkiaLibraries, nativeSkiaTree } from '../closure/nativeSkia'
import { bunEngineRoot } from '../desktop/bun-engine'
import { bundleDesktopApp } from '../desktop/bundle'
import { nativeBundleOptions } from '../native/bundle-options'
import { linkLinuxHost } from './link'
import { linuxArch, writeLinuxRuntime } from './runtime'

const { values } = parseArgs({
  options: {
    out: { type: 'string' },
    'runtime-out': { type: 'string' },
    entry: { type: 'string' },
    routes: { type: 'string' },
    config: { type: 'string' },
    'bundle-only': { type: 'boolean' },
    'node-api-headers': { type: 'string', default: '/usr/include/node' },
    'webgpu-bindings': { type: 'string' },
    sanitize: { type: 'string' },
  },
})
const sanitize = parseSanitize(values.sanitize ?? process.env.PEACH_SANITIZE)
const runtime = values['runtime-out']
if (
  process.platform !== 'linux' ||
  !values.out ||
  (runtime
    ? values.entry ||
      values.routes ||
      values['bundle-only'] ||
      values['webgpu-bindings'] ||
      sanitize
    : Boolean(values.entry) === Boolean(values.routes))
)
  throw new Error(
    'usage on Linux: build.ts --out <directory> (--entry <file> | --routes <directory> | --runtime-out <directory>)',
  )

const here = import.meta.dirname
const output = resolve(values.out)
const coreOutput = join(output, 'core')
const skia = process.env.PEACH_CLOSURE_SKIA ?? nativeSkiaTree().skia
const libraries = process.env.PEACH_CLOSURE_LIBS ?? nativeSkiaLibraries('host')
function run(command: string, args: string[], env = process.env) {
  execFileSync(command, args, { stdio: 'inherit', env })
}

mkdirSync(output, { recursive: true })
const bundle = join(output, 'app.js')
if (values.routes) {
  const config = await nativeBundleOptions(values.config, resolve(here, '../../../..'))
  const { code } = await bundleDesktopApp({
    platform: 'linux',
    root: config.projectRoot,
    plugins: config.plugins,
    routes: values.routes,
    reactNative: config.reactNative,
    output,
  })
  writeFileSync(bundle, code)
} else if (values.entry) {
  run(process.execPath, [
    'build',
    resolve(values.entry),
    '--target=bun',
    '--define=__DEV__=false',
    '--outfile=' + bundle,
  ])
}
if (values['bundle-only']) process.exit(0)

const arch = linuxArch()
const engine = await bunEngineRoot(`linux/${arch}`)
const template = join(engine, 'linux', arch, 'OneHost')
const compiler = join(engine, 'bun')

if (values['webgpu-bindings']) {
  const bindings = resolve(values['webgpu-bindings'])
  const platform = join('dist', `linux-${process.arch}`)
  const bindingsOutput = join(output, 'webgpu')
  mkdirSync(join(bindingsOutput, platform), { recursive: true })
  for (const file of [
    'index.js',
    'package.json',
    'LICENSE.md',
    join(platform, 'dawn.node'),
  ])
    copyFileSync(join(bindings, file), join(bindingsOutput, file))
}

run(process.execPath, [join(here, '../closure/build.ts'), 'native', 'library'], {
  ...process.env,
  PEACH_CLOSURE_OUT: coreOutput,
  ...(sanitize ? { PEACH_SANITIZE: sanitize } : {}),
})
await linkLinuxHost({
  output,
  coreArchive: join(coreOutput, 'native/libpeach-core.a'),
  skia,
  libraries,
  headers: resolve(values['node-api-headers']!),
  compiler: 'clang++',
  sanitize,
  strip: Boolean(runtime),
})
run(compiler, [
  'build',
  join(here, 'run.ts'),
  '--compile',
  '--no-aot',
  ...(runtime
    ? ['--minify', '--no-compile-autoload-dotenv', '--no-compile-autoload-bunfig']
    : []),
  '--compile-executable-path=' + template,
  '--outfile=' + join(output, 'one-linux-host'),
])
if (runtime) {
  writeLinuxRuntime(runtime, {
    arch,
    build: output,
    abi: readCoreABI(join(here, '../../native/core/peach_core.h')),
  })
}
