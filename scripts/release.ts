import { execFileSync, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { join, resolve } from 'node:path'

// release/manifest.json names every binary this release ships by digest. the native build
// support and the one executables are built outside this repository and already public
// where the manifest says; this script verifies each one there, then publishes packages/one.
// --dry-run verifies and stops before publishing.

type Artifact = { name: string; size: number; sha256: string }
export type ReleaseManifest = {
  version: string
  distTag: string
  origin: string
  pin: { sourceCommit: string; artifacts: Artifact[] } & Record<string, unknown>
  executables: Artifact[]
}

const digest = /^[0-9a-f]{64}$/
function artifacts(value: unknown, field: string): Artifact[] {
  if (
    !Array.isArray(value) ||
    !value.every(
      (item) =>
        typeof item?.name === 'string' &&
        /^[\w.-]+$/.test(item.name) &&
        Number.isInteger(item.size) &&
        typeof item.sha256 === 'string' &&
        digest.test(item.sha256),
    )
  )
    throw new Error(`release/manifest.json has an invalid ${field}`)
  return value
}

export async function readManifest(repo: string): Promise<ReleaseManifest> {
  const value = await Bun.file(join(repo, 'release/manifest.json')).json()
  if (
    !/^\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?$/.test(value?.version) ||
    typeof value.distTag !== 'string' ||
    typeof value.origin !== 'string' ||
    !/^[0-9a-f]{40}$/.test(value.pin?.sourceCommit)
  )
    throw new Error('release/manifest.json is invalid')
  artifacts(value.pin.artifacts, 'pin.artifacts')
  artifacts(value.executables, 'executables')
  return value
}

const sha256 = (bytes: Uint8Array) => createHash('sha256').update(bytes).digest('hex')

async function download(url: string) {
  if (url.startsWith('file:')) return Bun.file(new URL(url)).bytes()
  const response = await fetch(url, { signal: AbortSignal.timeout(600_000) })
  if (!response.ok) throw new Error(`${url} answered ${response.status}`)
  return new Uint8Array(await response.arrayBuffer())
}

if (import.meta.main) {
  const dryRun = process.argv.includes('--dry-run')
  const repo = resolve(import.meta.dir, '..')
  const manifest = await readManifest(repo)
  const origin = (process.env.ONE_RELEASE_ORIGIN ?? manifest.origin).replace(/\/$/, '')
  const { version, pin } = manifest
  const { name } = await Bun.file(join(repo, 'packages/one/package.json')).json()
  // every push to main runs this; only the push that carries a new version releases it
  const published = spawnSync('npm', ['view', `${name}@${version}`, 'version'], {
    encoding: 'utf8',
    windowsHide: true,
  })
  if (published.status === 0 && published.stdout.trim() === version) {
    console.log(`${name}@${version} is already on npm`)
    process.exit(0)
  }

  const verify = async (key: string, { name, size, sha256: expected }: Artifact) => {
    const body = await download(`${origin}/${key}`)
    if (body.byteLength !== size || sha256(body) !== expected)
      throw new Error(`${name} at ${origin}/${key} does not match release/manifest.json`)
    console.log(`verified ${name}  ${size} bytes  ${expected}`)
  }
  for (const archive of pin.artifacts)
    await verify(`one-native/archives/${archive.sha256}.tgz`, archive)
  const pinText = new TextDecoder().decode(
    await download(`${origin}/one-native/pins/${pin.sourceCommit}.json`),
  )
  if (JSON.stringify(JSON.parse(pinText)) !== JSON.stringify(pin))
    throw new Error(
      `one-native/pins/${pin.sourceCommit}.json differs from release/manifest.json`,
    )
  for (const executable of manifest.executables)
    await verify(`one-cli/${version}/${executable.name}`, executable)

  // the framework is public only once the native support it downloads is
  execFileSync(
    'npm',
    [
      'publish',
      '--access',
      'public',
      '--tag',
      manifest.distTag,
      ...(dryRun ? ['--dry-run'] : ['--provenance']),
    ],
    { cwd: join(repo, 'packages/one'), stdio: 'inherit', windowsHide: true },
  )
}
