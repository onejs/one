import { spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { prepareWebGpuPort } from '../../../scripts/canvaskit-webgpu-port.ts'
import { ensureNativeIncludeLink } from '../../closure/nativeSkia.ts'
import { assertStandaloneSkiaInputs } from '../../closure/wasmSkia.ts'

const here = dirname(fileURLToPath(import.meta.url))
const [skiaPath, outputPath, baselinePath, target, ...extra] = process.argv.slice(2)
if (
  !skiaPath ||
  !outputPath ||
  !baselinePath ||
  (target && target !== '--core') ||
  extra.length
)
  throw new Error(
    'expected a Skia build tree, output directory and baseline args.gn [--core]',
  )
const skia = resolve(skiaPath)
const output = resolve(outputPath)
const baseline = resolve(baselinePath)
const engine = resolve(here, '../../..')
const cores = process.env.TM_EXEC_CORES ?? '4'
assertStandaloneSkiaInputs(skia)
function run(command: string, args: string[], env = process.env) {
  const result = spawnSync(command, args, {
    stdio: 'inherit',
    cwd: skia,
    env,
    windowsHide: true,
  })
  if (result.error) throw result.error
  if (result.status !== 0) process.exit(result.status ?? 1)
}
mkdirSync(output, { recursive: true })
const { port, changed } = prepareWebGpuPort(skia, join(output, 'port'))
if (changed) rmSync(join(output, 'skia/canvaskit.js'), { force: true })
const native = join(engine, 'native')
for (const linked of [
  join(output, 'include/modules/canvaskit/peach'),
  join(skia, 'modules/canvaskit/peach'),
]) {
  ensureNativeIncludeLink(linked, native, 'wrong native include tree')
}
const args =
  readFileSync(baseline, 'utf8') +
  '\nskia_emdawnwebgpu_port = ' +
  JSON.stringify(port) +
  '\nextra_cflags = ' +
  JSON.stringify(['-I' + join(output, 'include')]) +
  '\n'
const libraries = join(output, 'skia')
mkdirSync(libraries, { recursive: true })
writeFileSync(join(libraries, 'args.gn'), args)
run(join(skia, 'bin/gn'), ['gen', libraries, '--root=' + skia])
run('ninja', [
  '-C',
  libraries,
  '-j' + cores,
  '-d',
  'keeprsp',
  'skia',
  'skparagraph',
  'skshaper',
  'skunicode_icu',
  'pathops',
])
console.log(JSON.stringify({ skia, libraries, port }))
if (target === '--core')
  run(
    'bun',
    ['--no-env-file', join(engine, 'core-abi/closure/build.ts'), 'webgpu', 'abi'],
    {
      ...process.env,
      PEACH_CLOSURE_SKIA: skia,
      PEACH_CLOSURE_LIBS: libraries,
      PEACH_CLOSURE_WEBGPU_PORT: port,
      PEACH_CLOSURE_OUT: join(output, 'core'),
    },
  )
