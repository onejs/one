// the arm64 Linux kernel a macOS host boots to run the Android Bun, with init.c as its
// embedded initramfs. one build serves every Android runtime; LinuxVM.swift boots it.
import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { availableParallelism, homedir } from 'node:os'
import { join, resolve } from 'node:path'
import { withKernelLock } from '../../../../../scripts/lib/kernel-lock'
import { builderArchive } from '../../../scripts/builder-archive'
import { androidBunNdk } from '../prepare-bun-engine'

const here = import.meta.dirname
const linux = '6.18.67'
const key = createHash('sha256').update(`linux-${linux}:ndk-${androidBunNdk}`)
for (const input of ['kernel.config', 'init.c'])
  key.update(readFileSync(join(here, input)))
const inputKey = key.digest('hex')
const output = join(
  process.env.XDG_CACHE_HOME ?? join(homedir(), '.cache'),
  'one/linux-vm',
  inputKey,
)
const ready = (directory: string) => existsSync(join(directory, 'Image'))

function sharedArchive() {
  const archive = builderArchive('linux-vm', inputKey, 'linux')
  if (!archive)
    throw new Error('The Linux VM kernel archive requires builder R2 credentials')
  return archive
}

export async function restoreLinuxVMKernel() {
  return withKernelLock(output + '.lock', async () => {
    if (!ready(output) && !(await sharedArchive().restore(output, ready)))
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
  const sdk = process.env.ANDROID_HOME
  if (!sdk) throw new Error('source the Android SDK environment first')
  const llvm = join(
    sdk,
    'ndk',
    androidBunNdk,
    'toolchains/llvm/prebuilt/linux-x86_64/bin/',
  )
  const make = (build: string, ...args: string[]) =>
    execFileSync(
      'make',
      ['-s', '-C', resolve(source), 'ARCH=arm64', 'LLVM=' + llvm, 'O=' + build, ...args],
      { encoding: 'utf8', stdio: ['ignore', 'pipe', 'inherit'] },
    )
  if (make(resolve(source), 'kernelversion').trim() !== linux)
    throw new Error(`Expected the Linux ${linux} source`)
  mkdirSync(join(output, '..'), { recursive: true })
  const stage = mkdtempSync(join(output, '../publish-'))
  try {
    const init = join(stage, 'init')
    execFileSync(llvm + 'clang', [
      '--target=aarch64-linux-android29',
      '-static',
      '-O2',
      '-s',
      '-Wall',
      '-Werror',
      '-o',
      init,
      join(here, 'init.c'),
    ])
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
    make(build, '-j' + availableParallelism(), 'Image')
    const image = join(stage, 'archive')
    mkdirSync(image)
    execFileSync('cp', [join(build, 'arch/arm64/boot/Image'), join(image, 'Image')])
    await sharedArchive().publish(image, ['Image'])
    console.log(inputKey)
  } finally {
    rmSync(stage, { recursive: true, force: true })
  }
}
