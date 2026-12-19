import { execFileSync, spawnSync } from 'node:child_process'
import {
  existsSync,
  mkdirSync,
  readFileSync,
  statSync,
  utimesSync,
  writeFileSync,
} from 'node:fs'
import { join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import pins from '../vendor/canvaskit-revisions.json' with { type: 'json' }
import { files, sha } from './canvaskit-build-utils.ts'

export function prepareWebGpuPort(skia: string, output: string) {
  const dawn = join(skia, 'third_party/externals/dawn')
  const emsdk = join(skia, 'third_party/externals/emsdk')
  for (const [path, revision] of [
    [dawn, pins.graphite.dawnRevision],
    [emsdk, pins.graphite.emsdkRevision],
    [
      join(skia, 'third_party/externals/webgpu-headers'),
      pins.graphite.webgpuHeadersRevision,
    ],
  ]) {
    const actual = execFileSync('git', ['-C', path, 'rev-parse', 'HEAD'], {
      encoding: 'utf8',
      windowsHide: true,
    }).trim()
    if (actual !== revision)
      throw new Error(`${path}: expected ${revision}, got ${actual}`)
  }
  function run(command: string, args: string[]) {
    const result = spawnSync(command, args, {
      stdio: ['ignore', 2, 2],
      cwd: skia,
      windowsHide: true,
    })
    if (result.error) throw result.error
    if (result.status !== 0) throw new Error(`${command} exited ${result.status}`)
  }
  mkdirSync(output, { recursive: true })
  // cmake regenerates its own build when Dawn's lists change, so an unchanged
  // configuration skips the configure step.
  const configure = [
    'cmake',
    '-S',
    dawn,
    '-B',
    output,
    '-GNinja',
    '-DCMAKE_MAKE_PROGRAM=' + join(skia, 'third_party/ninja/ninja'),
    '-DCMAKE_BUILD_TYPE=Release',
    '-DDAWN_ABSEIL_DIR=' + join(skia, 'third_party/externals/abseil-cpp'),
    '-DDAWN_JINJA2_DIR=' + join(skia, 'third_party/externals/jinja2'),
    '-DDAWN_MARKUPSAFE_DIR=' + join(skia, 'third_party/externals/markupsafe'),
    '-DDAWN_BUILD_TESTS=OFF',
    '-DDAWN_BUILD_SAMPLES=OFF',
    '-DDAWN_BUILD_PROTOBUF=OFF',
    '-DDAWN_SUPPORTS_CXX_MODULES=OFF',
    '-DDAWN_ENABLE_DESKTOP_GL=OFF',
    '-DDAWN_ENABLE_OPENGLES=OFF',
    '-DDAWN_ENABLE_VULKAN=OFF',
    '-DDAWN_ENABLE_NULL=OFF',
    '-DTINT_BUILD_CMD_TOOLS=OFF',
  ]
  const configured = join(output, 'peach-configure.json')
  if (
    !existsSync(join(output, 'build.ninja')) ||
    !existsSync(configured) ||
    readFileSync(configured, 'utf8') !== JSON.stringify(configure)
  ) {
    run(join(emsdk, 'upstream/emscripten/emcmake'), configure)
    writeFileSync(configured, JSON.stringify(configure))
  }
  // the package target copies every header afresh; an unchanged header keeps its
  // mtime so ninja does not recompile everything that includes it.
  const pkg = join(output, 'emdawnwebgpu_pkg')
  const before = new Map(
    (existsSync(pkg) ? files(pkg) : []).map((path) => [
      path,
      { sha: sha(readFileSync(path)), mtime: statSync(path).mtime },
    ]),
  )
  run('cmake', [
    '--build',
    output,
    '--target',
    'emdawnwebgpu_pkg',
    '-j' + (process.env.TM_EXEC_CORES ?? '4'),
  ])
  const port = join(output, 'emdawnwebgpu_pkg/emdawnwebgpu.port.py')
  let changed = false
  for (const path of files(pkg)) {
    const prior = before.get(path)
    if (prior?.sha === sha(readFileSync(path))) utimesSync(path, prior.mtime, prior.mtime)
    else changed = true
  }
  return { port, changed }
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  if (process.argv.length !== 4)
    throw new Error('expected pinned Graphite Skia tree and port output directory')
  console.log(prepareWebGpuPort(resolve(process.argv[2]), resolve(process.argv[3])).port)
}
