import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { cpSync, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync } from 'node:fs'
import { homedir } from 'node:os'
import { join, resolve } from 'node:path'
import { withKernelLock } from '../../../../scripts/lib/kernel-lock'
import { builderArchive } from '../../scripts/builder-archive'
import type { AndroidRuntimeTarget } from './runtime'

const here = import.meta.dirname
const revision = '39a2e9dee7c8d0f4eb087ca9c20ba9964db45fd0'
export const androidBunNdk = '27.1.12297006'
const key = createHash('sha256').update(
  `${revision}:arm64-v8a:android-release:lto:${androidBunNdk}:llvm-23.1.1:qemu-user-10.2.1:bionic-api-37`,
)
for (const input of [
  'bun-android-poll-fd.patch',
  'bun-engine.exports',
  'link-bun-engine.ts',
]) {
  key.update(readFileSync(join(here, input)))
}
const inputKey = key.digest('hex')
const cache = join(
  process.env.XDG_CACHE_HOME ?? join(homedir(), '.cache'),
  'one/bun-engine/android',
)
const output = join(cache, inputKey)
const files = ['libbun.so', 'embed.h', 'jsc', 'compiler']

function ready(directory: string) {
  return (
    existsSync(join(directory, 'libbun.so')) &&
    existsSync(join(directory, 'embed.h')) &&
    existsSync(join(directory, 'jsc/JavaScriptCore/JavaScript.h')) &&
    existsSync(join(directory, 'compiler/bun')) &&
    existsSync(join(directory, 'compiler/qemu-aarch64')) &&
    existsSync(join(directory, 'compiler/sysroot/system/bin/linker64'))
  )
}

function sharedArchive() {
  const archive = builderArchive('bun-engine', inputKey, 'android')
  if (!archive)
    throw new Error('Android Bun engine archives require builder R2 credentials')
  return archive
}

// AoT images name the runtime's os, so only the engine's own Android bun writes them. A Linux
// builder runs it under user-mode qemu with the bionic loader and libraries it links.
export function androidBunCompiler(
  engine: string,
  target: AndroidRuntimeTarget = 'android',
): [emulator: string, prefixFlag: '-L', sysroot: string, bun: string] {
  return [
    join(engine, 'compiler', target === 'android' ? 'qemu-aarch64' : 'qemu-x86_64'),
    '-L',
    join(engine, 'compiler/sysroot'),
    join(engine, 'compiler/bun'),
  ]
}

export async function restoreAndroidBunEngine() {
  return withKernelLock(output + '.lock', async () => {
    if (!ready(output) && !(await sharedArchive().restore(output, ready)))
      throw new Error(
        `Android Bun engine ${inputKey} is unpublished. See docs/infra/remote-builds/android.md.`,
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
    qemu,
    sysroot,
    ...extra
  ] = process.argv.slice(2)
  if (
    operation !== '--publish' ||
    !linkCommand ||
    !engineSource ||
    !jscHeaders ||
    !compiler ||
    !qemu ||
    !sysroot ||
    extra.length
  ) {
    throw new Error(
      'usage: prepare-bun-engine.ts --publish <Bun build directory>/bun-profile.link <Bun Engine source> <JavaScriptCore headers> <Android Bun executable> <static x86-64 qemu-aarch64> <bionic sysroot>',
    )
  }
  const header = (file: string) =>
    execFileSync('readelf', ['--file-header', '--program-headers', '--wide', file], {
      encoding: 'utf8',
    })
  const compilerHeader = header(compiler),
    qemuHeader = header(qemu)
  if (
    !/Machine:\s+AArch64/.test(compilerHeader) ||
    !compilerHeader.includes('/system/bin/linker64')
  )
    throw new Error('Expected the Android ARM64 Bun executable from the same build')
  if (
    !/Machine:\s+Advanced Micro Devices X86-64/.test(qemuHeader) ||
    qemuHeader.includes('INTERP')
  )
    throw new Error('Expected a static x86-64 qemu-aarch64')
  const sourceRevision = execFileSync('git', ['-C', engineSource, 'rev-parse', 'HEAD'], {
    encoding: 'utf8',
  }).trim()
  if (sourceRevision !== revision)
    throw new Error(`Expected Bun Engine source at ${revision}`)
  const archive = sharedArchive()
  mkdirSync(cache, { recursive: true })
  const stage = mkdtempSync(join(cache, 'publish-'))
  try {
    const library = join(stage, 'libbun.so')
    execFileSync(
      process.execPath,
      ['--no-env-file', join(here, 'link-bun-engine.ts'), resolve(linkCommand), library],
      {
        stdio: 'inherit',
      },
    )
    const elf = execFileSync(
      'readelf',
      ['--file-header', '--dyn-syms', '--wide', library],
      {
        encoding: 'utf8',
      },
    )
    if (!/Machine:\s+AArch64/.test(elf))
      throw new Error('Expected an Android ARM64 Bun template')
    for (const symbol of [
      'bun_embed_poll_fd',
      'bun_embed_set_worker_started',
      'bun_embed_post',
    ]) {
      if (!new RegExp(`\\bGLOBAL\\s+DEFAULT\\s+\\d+\\s+${symbol}\\b`).test(elf))
        throw new Error(`Android ARM64 Bun template does not export ${symbol}`)
    }
    cpSync(join(engineSource, 'embed.h'), join(stage, 'embed.h'))
    cpSync(jscHeaders, join(stage, 'jsc'), { recursive: true, dereference: true })
    mkdirSync(join(stage, 'compiler'))
    cpSync(compiler, join(stage, 'compiler/bun'))
    cpSync(qemu, join(stage, 'compiler/qemu-aarch64'))
    cpSync(sysroot, join(stage, 'compiler/sysroot'), {
      recursive: true,
      dereference: true,
    })
    if (!ready(stage)) throw new Error('Android Bun engine archive inputs are incomplete')
    await archive.publish(stage, files)
    console.log(inputKey)
  } finally {
    rmSync(stage, { recursive: true, force: true })
  }
}
