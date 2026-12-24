import { execFileSync } from 'node:child_process'
import {
  copyFileSync,
  existsSync,
  mkdirSync,
  readdirSync,
  symlinkSync,
  writeFileSync,
} from 'node:fs'
import { join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { readCoreABI } from '../apple/runtime'
import { nativeSkiaArguments } from '../closure/nativeSkia'
import { bunEngineRoot } from '../desktop/bun-engine'
import { buildDawnWithDxc, installWindowsDxc, windowsDxcRoot } from './dxc'
import { windowsHostExecutable, writeWindowsRuntime } from './runtime'

const {
  positionals: [stage],
  values,
} = parseArgs({
  allowPositionals: true,
  options: {
    skia: { type: 'string' },
    out: { type: 'string' },
    'node-api': { type: 'string' },
    'runtime-out': { type: 'string' },
  },
})
if (process.platform !== 'win32' || process.arch !== 'x64' || !values.skia || !values.out)
  throw new Error(
    'usage on Windows x64: build.ts (skia | host) --skia <source> --out <directory>',
  )
if (!process.env.PEACH_WINDOWS_LLVM || !process.env.VCToolsVersion)
  throw new Error(
    'set PEACH_WINDOWS_LLVM and use the x64 Visual Studio developer environment',
  )

const here = import.meta.dirname
const skia = resolve(values.skia)
const out = resolve(values.out)
const libraries = join(out, 'skia')
function run(command: string, args: string[], cwd = here, env = process.env) {
  execFileSync(command, args, { cwd, env, stdio: 'inherit', windowsHide: true })
}

if (stage === 'skia') {
  const include = join(libraries, 'include')
  const nativeLink = join(include, 'modules/canvaskit/peach')
  mkdirSync(join(include, 'modules/canvaskit'), { recursive: true })
  if (!existsSync(nativeLink))
    symlinkSync(resolve(here, '../../native'), nativeLink, 'junction')
  writeFileSync(
    join(libraries, 'args.gn'),
    nativeSkiaArguments('host', [include, join(here, '../closure')]),
  )
  run(join(skia, 'bin/gn.exe'), ['gen', libraries, '--root=' + skia])
  const dxc = await windowsDxcRoot(out)
  buildDawnWithDxc(skia, libraries, dxc, () =>
    run('ninja', [
      '-C',
      libraries,
      '-j2',
      'skia',
      'skparagraph',
      'skshaper',
      'skunicode_icu',
      'pathops',
      'svg',
    ]),
  )
} else if (stage === 'host' && values['node-api']) {
  const engine = await bunEngineRoot('windows/x64')
  const compiler = join(engine, 'bun.exe')
  const template = join(engine, 'windows', 'x64', 'OneHost.exe')

  run(process.execPath, [join(here, '../closure/build.ts'), 'native', 'library'], here, {
    ...process.env,
    PEACH_CLOSURE_SKIA: skia,
    PEACH_CLOSURE_LIBS: libraries,
    PEACH_CLOSURE_OUT: join(out, 'core'),
  })
  const node = resolve(values['node-api'])
  const host = join(out, 'host')
  const archives = readdirSync(libraries)
    .filter(
      (name) => name.endsWith('.lib') && !/^(tint_combined|skparagraph)\.lib$/.test(name),
    )
    .map((name) => join(libraries, name))
  const dependencies = [
    join(out, 'core/native/peach-core.lib'),
    ...archives,
    join(node, 'node.lib'),
  ]
  const includes = [
    join(node, 'include/node'),
    skia,
    join(here, '../../native/third_party/yoga'),
    join(skia, 'third_party/externals/dawn/include'),
    join(libraries, 'gen/third_party/dawn/include'),
  ]
  run('msbuild', [
    'PeachWindows.vcxproj',
    '-restore',
    '-m',
    '-p:Configuration=Release',
    '-p:Platform=x64',
    '-p:OutDir=' + host + '/',
    '-p:IntDir=' + join(out, 'vcx') + '/',
    '-p:PeachIncludes=' + includes.join('%3B'),
    '-p:PeachLibraries=' + dependencies.join('%3B'),
  ])
  installWindowsDxc(await windowsDxcRoot(out), host)
  copyFileSync(
    join(skia, 'third_party/externals/icu/common/icudtl.dat'),
    join(host, 'icudtl.dat'),
  )
  run(compiler, [
    'build',
    join(here, 'run.ts'),
    '--compile',
    '--windows-hide-console',
    '--no-aot',
    '--compile-executable-path=' + template,
    '--outfile=' + join(host, windowsHostExecutable),
  ])
  if (values['runtime-out']) {
    const abi = readCoreABI(join(here, '../../native/core/peach_core.h'))
    const git = (...args: string[]) =>
      execFileSync('git', args, {
        cwd: join(here, '../../../..'),
        encoding: 'utf8',
        windowsHide: true,
      }).trim()
    const changed = git('status', '--porcelain', '--untracked-files=no', '--', '.')
    if (changed)
      throw new Error('The Windows runtime needs committed source:\n' + changed)
    await writeWindowsRuntime(
      values['runtime-out'],
      host,
      abi,
      git('rev-parse', 'HEAD:./'),
    )
  }
} else {
  throw new Error(
    'expected skia, or host with --node-api <headers and import library> [--runtime-out <directory>]',
  )
}
