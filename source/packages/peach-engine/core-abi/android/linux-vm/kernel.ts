// the arm64 Linux kernel a macOS host boots to run the Android Bun, with init.c as its
// embedded initramfs. one build serves every Android runtime; LinuxVM.swift boots it.
import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { availableParallelism, homedir } from 'node:os'
import { join, resolve } from 'node:path'
import { withKernelLock } from '../../../../../scripts/lib/kernel-lock'
import { builderArchive } from '../../../scripts/builder-archive'
import { androidClang, androidNdkToolchain, androidNdkVersion, androidSdk } from '../sdk'

const here = import.meta.dirname
const linux = '6.18.67'
const key = createHash('sha256').update(`linux-${linux}:ndk-${androidNdkVersion}`)
for (const input of ['kernel.config', 'init.c'])
  key.update(readFileSync(join(here, input)))
const inputKey = key.digest('hex')
const output = join(
  process.env.XDG_CACHE_HOME ?? join(homedir(), '.cache'),
  'one/linux-vm',
  inputKey,
)
const ready = (directory: string) => existsSync(join(directory, 'Image'))

export function linuxVMKernelArchive() {
  const archive = builderArchive('linux-vm', inputKey, 'linux')
  if (!archive)
    throw new Error('The Linux VM kernel archive requires builder R2 credentials')
  return archive
}

// the launcher that boots the kernel, ad hoc signed with the virtualization entitlement
export function compileLinuxVMLauncher(launcher: string) {
  const source = join(here, 'LinuxVM')
  // runner-toolchain-platform: darwin
  execFileSync(
    'xcrun',
    ['swiftc', '-O', '-target', 'arm64-apple-macos13', '-o', launcher, source + '.swift'],
    { windowsHide: true },
  )
  // runner-toolchain-platform: darwin
  execFileSync(
    'codesign',
    ['--force', '--sign', '-', '--entitlements', source + '.entitlements', launcher],
    { windowsHide: true },
  )
  return launcher
}

// a source build's launcher, cached by its source
export function linuxVMLauncher() {
  const digest = createHash('sha256')
  for (const input of ['LinuxVM.swift', 'LinuxVM.entitlements'])
    digest.update(readFileSync(join(here, input)))
  const directory = join(output, '../../linux-vm-launcher', digest.digest('hex'))
  const launcher = join(directory, 'one-linux-vm')
  if (existsSync(launcher)) return launcher
  mkdirSync(directory, { recursive: true })
  const staged = mkdtempSync(join(directory, 'stage-'))
  compileLinuxVMLauncher(join(staged, 'one-linux-vm'))
  renameSync(join(staged, 'one-linux-vm'), launcher)
  rmSync(staged, { recursive: true, force: true })
  return launcher
}

export async function restoreLinuxVMKernel() {
  return withKernelLock(output + '.lock', async () => {
    if (!ready(output) && !(await linuxVMKernelArchive().restore(output, ready)))
      throw new Error(
        `Linux VM kernel ${inputKey} is unpublished. See docs/infra/remote-builds/android.md.`,
      )
    return join(output, 'Image')
  })
}

if (import.meta.main) {
  const [operation, source, ...extra] = process.argv.slice(2)
  if (operation !== '--publish' || !source || extra.length)
    throw new Error(`usage: kernel.ts --publish <Linux ${linux} source>`)
  const sdk = androidSdk()
  const ndk = join(sdk, 'ndk', androidNdkVersion)
  const llvm = join(androidNdkToolchain(ndk), 'bin') + '/'
  const clang = androidClang(ndk, 'aarch64')
  const make = (build: string, ...args: string[]) =>
    execFileSync(
      'make',
      ['-s', '-C', resolve(source), 'ARCH=arm64', 'LLVM=' + llvm, 'O=' + build, ...args],
      { encoding: 'utf8', stdio: ['ignore', 'pipe', 'inherit'], windowsHide: true },
    )
  if (make(resolve(source), 'kernelversion').trim() !== linux)
    throw new Error(`Expected the Linux ${linux} source`)
  mkdirSync(join(output, '..'), { recursive: true })
  const stage = mkdtempSync(join(output, '../publish-'))
  try {
    const init = join(stage, 'init')
    execFileSync(
      clang.cc,
      [
        clang.target,
        '-static',
        '-O2',
        '-s',
        '-Wall',
        '-Werror',
        '-o',
        init,
        join(here, 'init.c'),
      ],
      { windowsHide: true },
    )
    const list = join(stage, 'initramfs.list')
    writeFileSync(
      list,
      [
        'dir /dev 755 0 0',
        'nod /dev/console 600 0 0 c 5 1',
        'dir /proc 755 0 0',
        'dir /sys 755 0 0',
        'dir /run 755 0 0',
        'dir /run/one 755 0 0',
        `file /init ${init} 755 0 0`,
      ].join('\n') + '\n',
    )
    const config = join(stage, 'all.config')
    writeFileSync(
      config,
      readFileSync(join(here, 'kernel.config'), 'utf8') +
        `CONFIG_INITRAMFS_SOURCE="${list}"\n`,
    )
    const build = join(stage, 'build')
    make(build, 'KCONFIG_ALLCONFIG=' + config, 'allnoconfig')
    const configured = readFileSync(join(build, '.config'), 'utf8')
    for (const line of readFileSync(join(here, 'kernel.config'), 'utf8')
      .trim()
      .split('\n'))
      if (!configured.includes(line + '\n'))
        throw new Error(`The kernel configuration dropped ${line}`)
    const jobs =
      Number(
        process.env.TM_EXEC_CPU_CORES ||
          process.env.CONTRAST_HEAVY_CPU_CORES ||
          process.env.JOBS,
      ) || availableParallelism()
    make(build, '-j' + jobs, 'Image')
    const image = join(stage, 'archive')
    mkdirSync(image)
    execFileSync('cp', [join(build, 'arch/arm64/boot/Image'), join(image, 'Image')], {
      windowsHide: true,
    })
    await linuxVMKernelArchive().publish(image, ['Image'])
    console.log(inputKey)
  } finally {
    rmSync(stage, { recursive: true, force: true })
  }
}
