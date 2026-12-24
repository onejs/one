import { constants } from 'node:fs'
import { access, chmod, mkdir, mkdtemp, realpath, rename, rm } from 'node:fs/promises'
import { homedir } from 'node:os'
import { basename, delimiter, dirname, join, resolve } from 'node:path'
import { nativeReleaseOrigin } from '../../../packages/one-native-engine/src/verifiedDownload'
import {
  hasVerifiedFile,
  withRuntimeInstallLock,
} from '../../../packages/one-native-engine/src/verifiedDownload'
import {
  loadBuilderR2Credentials,
  readR2Object,
} from '../../../packages/peach-engine/scripts/s3'
import hostPins from './host-bun-pins.json'

export const releaseBucket = 'soot-cf-demo-files'

export function bunHostPrefix(fork: string) {
  return 'builder-cache/one-v3-release/v1/bun-hosts/' + fork
}

export type BunHostPin = {
  fork: string
  archive: string
  binary: string
}

export const standaloneTargets = [
  'bun-darwin-arm64',
  'bun-linux-x64',
  'bun-linux-arm64',
] as const
// publish-windows.ts adds it to a version the other targets already released
export const windowsStandaloneTarget = 'bun-windows-x64' as const
export type StandaloneTarget =
  | (typeof standaloneTargets)[number]
  | typeof windowsStandaloneTarget
export const engineBuilds = hostPins satisfies Record<
  StandaloneTarget | 'bun-darwin-x64',
  BunHostPin & { directory: string }
>
function bunName({ binary }: BunHostPin) {
  return binary === engineBuilds[windowsStandaloneTarget].binary ? 'bun.exe' : 'bun'
}

// the pinned Bun that runs One here
function hostBunTarget() {
  const platform = process.platform === 'win32' ? 'windows' : process.platform
  const target = Object.keys(engineBuilds).find(
    (value): value is keyof typeof engineBuilds =>
      value === `bun-${platform}-${process.arch}`,
  )
  if (!target) throw new Error(`One has no pinned Bun for ${platform} ${process.arch}`)
  return target
}

export function hostStandaloneTarget() {
  const host = hostBunTarget()
  const target = [...standaloneTargets, windowsStandaloneTarget].find(
    (value) => value === host,
  )
  if (!target) throw new Error('Compiling One requires a supported host')
  return target
}

export function linuxOneBunTarget(platform: string) {
  if (platform === 'linux/amd64') return 'bun-linux-x64'
  if (platform === 'linux/arm64') return 'bun-linux-arm64'
  throw new Error('Unsupported One builder platform ' + platform)
}

export async function releaseBun(target: keyof typeof engineBuilds) {
  const pin = engineBuilds[target]
  const work = process.env.BUN_ENGINE_WORK
  if (!work) return fetchBunHost(pin)
  const executable = resolve(work, 'bun-src/build', pin.directory, 'bun')
  await access(executable, constants.X_OK).catch((cause) => {
    throw new Error(`Build the pinned Bun engine at ${executable} before compiling One`, {
      cause,
    })
  })
  return executable
}

export async function fetchBunHost(pin: BunHostPin) {
  // the engine build workspace is disposable while a running host still spawns children.
  const cache = join(homedir(), '.cache/one/bun-engine/hosts', pin.archive)
  const executable = join(cache, bunName(pin))
  if (await hasVerifiedFile(executable, pin.binary)) return executable
  return withRuntimeInstallLock(cache, async () => {
    if (await hasVerifiedFile(executable, pin.binary)) return executable
    // a builder without fleet credentials takes the same pinned archive from One's public origin
    const archive = loadBuilderR2Credentials()
      ? await readR2Object(
          bunHostPrefix(pin.fork) + '/archives/' + pin.archive + '.tgz',
          60_000,
          releaseBucket,
        )
      : await fetch(`${nativeReleaseOrigin()}/archives/${pin.archive}.tgz`, {
          signal: AbortSignal.timeout(300_000),
        }).then(async (response) =>
          response.ok ? Buffer.from(await response.arrayBuffer()) : undefined,
        )
    if (
      !archive ||
      new Bun.CryptoHasher('sha256').update(archive).digest('hex') !== pin.archive
    ) {
      throw new Error('Missing or invalid Bun host archive ' + pin.archive)
    }
    const staging = await mkdtemp(cache + '-')
    try {
      await new Bun.Archive(Bun.gunzipSync(new Uint8Array(archive))).extract(staging)
      const candidate = join(staging, bunName(pin))
      if (!(await hasVerifiedFile(candidate, pin.binary)))
        throw new Error(`Invalid Bun host executable in ${pin.archive}`)
      await chmod(candidate, 0o755)
      await mkdir(cache, { recursive: true })
      await rename(candidate, executable)
      return executable
    } finally {
      await rm(staging, { recursive: true, force: true })
    }
  })
}

export async function enterOneBun() {
  const target = hostBunTarget()
  const running = await realpath(process.execPath)
  const binary =
    !process.env.BUN_ENGINE_WORK &&
    basename(running) === bunName(engineBuilds[target]) &&
    (await hasVerifiedFile(running, engineBuilds[target].binary))
      ? running
      : await realpath(await releaseBun(target))
  const directory = dirname(binary)
  const rest = (process.env.PATH ?? '')
    .split(delimiter)
    .filter((entry) => entry && entry !== directory)
  process.env.PATH = [directory, ...rest].join(delimiter)
  if (running === binary) return
  const argv = [binary, ...process.execArgv, ...process.argv.slice(1)]
  // windows cannot replace a process image, so the pinned Bun runs as a child
  if (process.platform === 'win32') {
    const child = Bun.spawnSync(argv, {
      stdio: ['inherit', 'inherit', 'inherit'],
      env: process.env,
    })
    process.exit(child.exitCode ?? 1)
  }
  process.execve!(binary, argv, process.env)
}

if (import.meta.main) {
  const intel = process.argv[2] === 'bun-darwin-x64'
  const binary = await releaseBun(intel ? 'bun-darwin-x64' : hostStandaloneTarget())
  console.log(binary)
}
