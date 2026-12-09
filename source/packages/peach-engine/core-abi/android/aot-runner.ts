import { realpathSync } from 'node:fs'
import { userInfo } from 'node:os'
import type { AndroidRuntimeTarget } from './runtime'

const appleSilicon = process.platform === 'darwin' && process.arch === 'arm64'

export function requireAndroidBuildHost(target: AndroidRuntimeTarget) {
  if (process.platform === 'linux' && process.arch === 'x64') return
  if (appleSilicon && target === 'android') return
  if (target === 'android-x86_64')
    throw new Error('One Android x86_64 builds require a Linux x86_64 host')
  throw new Error('One Android builds require Linux x86_64 or Apple Silicon macOS')
}

function bindMount(path: string, readOnly = false) {
  // Docker parses --mount as CSV. Escape the fields so paths may contain commas.
  const source = `"source=${realpathSync(path).replaceAll('"', '""')}"`
  const target = `"target=${path.replaceAll('"', '""')}"`
  return ['type=bind', source, target, ...(readOnly ? ['readonly'] : [])].join(',')
}

export function androidBunCommand(
  compiler: readonly [string, ...string[]],
  runtime: string,
  work: string,
): readonly [string, ...string[]] {
  if (!appleSilicon) return compiler

  const docker = Bun.which('docker')
  if (!docker)
    throw new Error('One Android builds on macOS require Docker with Linux containers')

  const { uid, gid } = userInfo()
  // Format 1 runtimes ship Linux x86_64 QEMU even when the Android target is ARM64.
  return [
    docker,
    'run',
    '--rm',
    '--platform=linux/amd64',
    '--network=none',
    '--user',
    `${uid}:${gid}`,
    '--env=HOME=/tmp',
    '--env=NODE_ENV',
    '--env=BUN_AOT_REPLACE_WRITTEN',
    '--workdir',
    work,
    '--mount',
    bindMount(work),
    ...(runtime === work ? [] : ['--mount', bindMount(runtime, true)]),
    'ubuntu:24.04',
    ...compiler,
  ]
}
