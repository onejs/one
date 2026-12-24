import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  chmodSync,
  existsSync,
  mkdtempSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { basename, dirname, join, resolve } from 'node:path'
import { bunExecutable } from '@one/bundler/bun-process'

const DEFAULT_CLI_ORIGIN = 'https://r2.peachsim.com/one-cli'
const VERSION_PATTERN = /^[0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?$/
const SHA256_PATTERN = /^[a-f0-9]{64}$/
const CHANNELS = new Set(['preview', 'latest'])

export type StandaloneCli = { version: string; channel: string }

function cliArtifactName(): string {
  if (process.platform === 'win32' && process.arch === 'x64') return 'one-windows-x64.exe'
  const platform =
    process.platform === 'darwin'
      ? 'darwin'
      : process.platform === 'linux'
        ? 'linux'
        : undefined
  if (!platform)
    throw new Error('one upgrade currently supports macOS, Linux and Windows x64')
  const arch =
    process.arch === 'arm64' ? 'arm64' : process.arch === 'x64' ? 'x64' : undefined
  if (!arch) throw new Error(`one upgrade does not support ${process.arch}`)
  if (platform === 'darwin' && arch !== 'arm64')
    throw new Error(
      'one standalone binary on macOS currently supports Apple Silicon (arm64)',
    )
  return `one-${platform}-${arch}`
}

async function fetchText(url: string, timeoutMs = 15_000): Promise<string> {
  const response = await fetch(url, { signal: AbortSignal.timeout(timeoutMs) })
  if (!response.ok) throw new Error(`GET ${url} failed (${response.status})`)
  return (await response.text()).trim()
}

async function fetchBytes(url: string, timeoutMs = 120_000): Promise<Uint8Array> {
  const response = await fetch(url, { signal: AbortSignal.timeout(timeoutMs) })
  if (!response.ok) throw new Error(`GET ${url} failed (${response.status})`)
  return new Uint8Array(await response.arrayBuffer())
}

function verifyCandidate(candidatePath: string, expectedVersion: string) {
  const env = { ...process.env }
  delete env.BUN_BE_BUN
  const result = spawnSync(candidatePath, ['--version'], {
    encoding: 'utf8',
    timeout: 15_000,
    env,
    windowsHide: true,
  })
  const reported = result.stdout?.trim() ?? ''
  if (result.status !== 0 || reported !== `one v${expectedVersion}`)
    throw new Error(
      `downloaded one executable reported ${reported || 'no version'}; expected one v${expectedVersion}`,
    )
}

export async function runOneUpgrade(
  options: { check?: boolean; to?: string; channel?: string },
  standalone?: StandaloneCli,
) {
  if (!standalone)
    throw new Error(
      'one upgrade only applies to the standalone binary; update via your package manager or reinstall from the installer script',
    )
  const channel = options.channel ?? standalone.channel
  if (!CHANNELS.has(channel))
    throw new Error(`one upgrade --channel must be preview or latest (got ${channel})`)
  const origin = (process.env.ONE_CLI_ORIGIN ?? DEFAULT_CLI_ORIGIN).replace(/\/+$/, '')
  const current = standalone.version
  const target = options.to
    ? options.to.replace(/^v/, '')
    : await fetchText(
        // a release reaches windows after the other platforms, so its channel moves later
        `${origin}/channels/${channel}${process.platform === 'win32' ? '-windows-x64' : ''}`,
      )
  if (!VERSION_PATTERN.test(target)) throw new Error(`invalid one version: ${target}`)

  if (target === current) {
    console.log(`one v${current} (up to date)`)
    return
  }
  // preview suffixes are commit hashes, so their order says nothing about age
  const samePreview =
    current.includes('-preview.') &&
    target.startsWith(current.split('-preview.')[0] + '-preview.')
  if (!options.to && !samePreview && Bun.semver.order(target, current) < 0) {
    console.log(`one v${current} is newer than ${channel} (v${target}).`)
    return
  }
  if (options.check) {
    const flags = options.to
      ? ` --to ${target}`
      : options.channel
        ? ` --channel ${channel}`
        : ''
    console.log(`one v${current} -> v${target} available. Run \`one upgrade${flags}\`.`)
    return
  }

  console.log(`one v${current} -> v${target}`)
  await installOneExecutable(resolve(bunExecutable), target, origin)
  console.log(`updated to one v${target}`)
}

export async function installOneExecutable(
  executablePath: string,
  version: string,
  origin: string,
) {
  const artifact = cliArtifactName()
  const artifactUrl = `${origin}/${version}/${artifact}`
  const expectedSha = await fetchText(`${artifactUrl}.sha256`)
  if (!SHA256_PATTERN.test(expectedSha))
    throw new Error(`one update service returned an invalid checksum for ${artifact}`)

  console.error(`Downloading One ${version} (${artifact})`)
  const bytes = await fetchBytes(artifactUrl)
  const actualSha = createHash('sha256').update(bytes).digest('hex')
  if (actualSha !== expectedSha)
    throw new Error(
      `downloaded one executable failed verification (expected ${expectedSha}, got ${actualSha})`,
    )

  const tempDir = mkdtempSync(join(dirname(executablePath), '.one-upgrade-'))
  const candidatePath = join(tempDir, basename(executablePath))
  try {
    writeFileSync(candidatePath, bytes, { mode: 0o755 })
    chmodSync(candidatePath, 0o755)
    verifyCandidate(candidatePath, version)
    // windows renames a running executable but never replaces it. the next upgrade
    // deletes the copy this one is running from
    if (process.platform === 'win32' && existsSync(executablePath)) {
      const running = executablePath + '.old'
      rmSync(running, { force: true })
      renameSync(executablePath, running)
    }
    renameSync(candidatePath, executablePath)
  } finally {
    rmSync(tempDir, { recursive: true, force: true })
  }
}
