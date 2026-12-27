import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  chmodSync,
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { withKernelLock } from '../../../../scripts/lib/kernel-lock'
import { builderArchive } from '../../scripts/builder-archive'
import { androidCompilerCommand } from './compiler'
import { linuxVMLauncher, restoreLinuxVMKernel } from './linux-vm/kernel'
import { androidBunNdk } from './sdk'
import type { AndroidRuntimeTarget } from './runtime'

const here = import.meta.dirname
const revision = '39a2e9dee7c8d0f4eb087ca9c20ba9964db45fd0'
// the x86_64 engine builds for the baseline x86-64 instruction set that emulators expose;
// only the arm64 compiler needs an emulator on a Linux x86_64 builder
const engines = {
  android: { build: 'arm64-v8a:android-release', machine: 'AArch64' },
  'android-x86_64': {
    build: 'x86_64:android-release:baseline',
    machine: 'Advanced Micro Devices X86-64',
  },
} as const
const arm64Emulator = 'compiler/qemu-aarch64'
// any edit to these files, even one the engine never sees, needs a newly published engine
const linkInputs = ['bun-android.patch', 'bun-engine.exports', 'link-bun-engine.ts'].map(
  (input) => readFileSync(join(here, input)),
)
// the engine functions a phone's launch runs. the trim step keeps what the link lists together
const startupOrder = join(here, 'bun-startup.order')
const cache = join(
  process.env.XDG_CACHE_HOME ?? join(homedir(), '.cache'),
  'one/bun-engine/android',
)
const files = ['libbun.so', 'embed.h', 'jsc', 'compiler']

function engineKey(target: AndroidRuntimeTarget) {
  const key = createHash('sha256').update(
    `${revision}:${engines[target].build}:lto:trimmable:${androidBunNdk}:llvm-23.1.1:qemu-user-10.2.1:bionic-api-37`,
  )
  for (const input of linkInputs) key.update(input)
  if (target === 'android') key.update(readFileSync(startupOrder))
  return key.digest('hex')
}

const ready = (target: AndroidRuntimeTarget) => (directory: string) =>
  existsSync(join(directory, 'libbun.so')) &&
  existsSync(join(directory, 'embed.h')) &&
  existsSync(join(directory, 'jsc/JavaScriptCore/JavaScript.h')) &&
  existsSync(join(directory, 'compiler/bun')) &&
  (target !== 'android' || existsSync(join(directory, arm64Emulator))) &&
  existsSync(join(directory, 'compiler/sysroot/system/bin/linker64'))

export function androidBunEngineArchive(target: AndroidRuntimeTarget) {
  return sharedArchive(engineKey(target))
}

function sharedArchive(key: string) {
  const archive = builderArchive('bun-engine', key, 'android')
  if (!archive)
    throw new Error('Android Bun engine archives require builder R2 credentials')
  return archive
}

// AoT images name the runtime's os, so only the engine's own Android bun writes them, with
// the bionic loader and libraries it links. an x86_64 Linux host runs the x86_64 one natively
export function androidBunCompilerFiles(engine: string, target: AndroidRuntimeTarget) {
  return {
    bun: join(engine, 'compiler/bun'),
    sysroot: join(engine, 'compiler/sysroot'),
    emulator: target === 'android' ? join(engine, arm64Emulator) : undefined,
  }
}

export async function androidBunCompiler(
  engine: string,
  target: AndroidRuntimeTarget,
  work: string,
): Promise<[string, ...string[]]> {
  const { bun, sysroot, emulator } = androidBunCompilerFiles(engine, target)
  const vm = process.platform === 'darwin'
  if (!vm && emulator) return androidCompilerCommand(sysroot, bun, emulator)
  // the Mac VM and native Linux x86_64 both execute the linker, archived without +x
  const staged = join(work, 'android-sysroot')
  rmSync(staged, { recursive: true, force: true })
  cpSync(sysroot, staged, { recursive: true })
  chmodSync(join(staged, 'system/bin/linker64'), 0o755)
  return vm
    ? [linuxVMLauncher(), await restoreLinuxVMKernel(), staged, bun]
    : androidCompilerCommand(staged, bun, undefined)
}

export async function restoreAndroidBunEngine(target: AndroidRuntimeTarget = 'android') {
  const key = engineKey(target)
  const output = join(cache, key)
  return withKernelLock(output + '.lock', async () => {
    if (
      !ready(target)(output) &&
      !(await sharedArchive(key).restore(output, ready(target)))
    )
      throw new Error(
        `Android Bun engine ${key} for ${target} is unpublished. See docs/infra/remote-builds/android.md.`,
      )
    return output
  })
}

if (import.meta.main) {
  const [
    operation,
    linkCommand,
    engineSource,
    jscHeaders,
    compiler,
    sysroot,
    qemu,
    ...extra
  ] = process.argv.slice(2)
  if (
    operation !== '--publish' ||
    !linkCommand ||
    !engineSource ||
    !jscHeaders ||
    !compiler ||
    !sysroot ||
    extra.length
  ) {
    throw new Error(
      'usage: prepare-bun-engine.ts --publish <Bun build directory>/bun-profile.link <Bun Engine source> <JavaScriptCore headers> <Android Bun executable> <bionic sysroot> [<static x86-64 qemu-aarch64, for arm64>]',
    )
  }
  const header = (file: string) =>
    execFileSync('readelf', ['--file-header', '--program-headers', '--wide', file], {
      encoding: 'utf8',
      windowsHide: true,
    })
  const compilerHeader = header(compiler)
  // the executable names the engine's target
  const target = (['android', 'android-x86_64'] as const).find((candidate) =>
    new RegExp(`Machine:\\s+${engines[candidate].machine}`).test(compilerHeader),
  )
  if (!target || !compilerHeader.includes('/system/bin/linker64'))
    throw new Error(
      'Expected an Android ARM64 or x86_64 Bun executable from the same build',
    )
  const { machine } = engines[target]
  if (target === 'android' && !qemu) throw new Error('An arm64 engine needs qemu-aarch64')
  if (target !== 'android' && qemu) throw new Error('An x86_64 engine runs without qemu')
  if (qemu) {
    const qemuHeader = header(qemu)
    if (
      !/Machine:\s+Advanced Micro Devices X86-64/.test(qemuHeader) ||
      qemuHeader.includes('INTERP')
    )
      throw new Error('Expected a static x86-64 qemu-aarch64')
  }
  const sourceRevision = execFileSync('git', ['-C', engineSource, 'rev-parse', 'HEAD'], {
    encoding: 'utf8',
    windowsHide: true,
  }).trim()
  if (sourceRevision !== revision)
    throw new Error(`Expected Bun Engine source at ${revision}`)
  const key = engineKey(target)
  const archive = sharedArchive(key)
  mkdirSync(cache, { recursive: true })
  const stage = mkdtempSync(join(cache, 'publish-'))
  // the link runs from the directory of its command
  const command = join(dirname(resolve(linkCommand)), 'bun-profile.ordered.link')
  try {
    const link = readFileSync(linkCommand, 'utf8')
    writeFileSync(
      command,
      target === 'android'
        ? link.replace(
            ' -pie ',
            ` -pie -Wl,--symbol-ordering-file=${startupOrder} -Wl,--no-warn-symbol-ordering `,
          )
        : link,
    )
    const library = join(stage, 'libbun.so')
    execFileSync(
      process.execPath,
      ['--no-env-file', join(here, 'link-bun-engine.ts'), command, library],
      {
        stdio: 'inherit',
        windowsHide: true,
      },
    )
    const elf = execFileSync(
      'readelf',
      ['--file-header', '--dyn-syms', '--wide', library],
      {
        encoding: 'utf8',
        windowsHide: true,
      },
    )
    if (!new RegExp(`Machine:\\s+${machine}`).test(elf))
      throw new Error(`Expected an Android ${target} Bun template`)
    for (const symbol of [
      'bun_embed_poll_fd',
      'bun_embed_set_worker_started',
      'bun_embed_post',
    ]) {
      if (!new RegExp(`\\bGLOBAL\\s+DEFAULT\\s+\\d+\\s+${symbol}\\b`).test(elf))
        throw new Error(`Android ${target} Bun template does not export ${symbol}`)
    }
    cpSync(join(engineSource, 'embed.h'), join(stage, 'embed.h'))
    cpSync(jscHeaders, join(stage, 'jsc'), { recursive: true, dereference: true })
    mkdirSync(join(stage, 'compiler'))
    cpSync(compiler, join(stage, 'compiler/bun'))
    if (qemu) cpSync(qemu, join(stage, arm64Emulator))
    cpSync(sysroot, join(stage, 'compiler/sysroot'), {
      recursive: true,
      dereference: true,
    })
    if (!ready(target)(stage))
      throw new Error('Android Bun engine archive inputs are incomplete')
    await archive.publish(stage, files)
    console.log(key)
  } finally {
    rmSync(stage, { recursive: true, force: true })
  }
}
