import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { createReadStream, existsSync } from 'node:fs'
import { mkdir, mkdtemp, rm } from 'node:fs/promises'
import { homedir } from 'node:os'
import { join } from 'node:path'
import { removeRetrying, renameRetrying } from '@one/host-paths/files'

// commit is the onejs/bun-engine commit the release is tagged at. One's darwin host Bun
// (host-bun-pins.json) compiles programs for this runtime and is built from hostCommit
export const appleRelease = {
  version: '0.2.12-canary.upstream-main',
  digest: 'dd16e0f8b5cfb06758c3029fdeb802e389654fac12ee511d0e0614e36e9376ea',
  commit: '7604266c40dbdb2cd3cf0893160869a4d7ef367f',
  // the darwin method-table fix and macos subprocess relink leave the 0.2.10 host compatible
  hostCommit: '193f9c832a949f70ae918f1e9cf53309ea7f4671',
}

// a desktop release's relink kit holds its objects and link response files instead of a linked host
export async function bunEngineRoot(
  platform: string,
  desktop?: { version: string; digest: string; relink?: boolean },
) {
  const { version, digest } = desktop ?? appleRelease
  const relink = desktop?.relink === true
  const archiveTarget = desktop ? platform.replace('/', '-') : 'ios'
  const archiveName = relink
    ? `bun-engine-${version}-${archiveTarget}-relink.tar.zst`
    : `bun-engine-${version}-${archiveTarget}.tar.gz`
  const suffix = desktop && platform === 'windows/x64' ? '.exe' : ''
  const compiler = 'bun' + suffix
  const runtime = join(platform, desktop ? 'OneHost' + suffix : 'BunEngine.o')
  const explicit = process.env.ONE_BUN_ENGINE_DIR
  const cacheHome = !desktop
    ? join(homedir(), 'Library/Caches')
    : process.platform === 'win32'
      ? (process.env.LOCALAPPDATA ?? join(homedir(), 'AppData/Local'))
      : (process.env.XDG_CACHE_HOME ?? join(homedir(), '.cache'))
  const cache = join(cacheHome, 'one/bun-engine', version)
  const root = relink
    ? undefined
    : (explicit ?? (desktop ? undefined : join(cache, 'bun-engine')))
  const ready = (directory: string) =>
    relink
      ? existsSync(join(directory, 'runtime.rsp'))
      : existsSync(join(directory, runtime)) && existsSync(join(directory, compiler))
  if (root !== undefined && ready(root)) return root
  if (explicit && !relink)
    throw new Error(`ONE_BUN_ENGINE_DIR must contain ${compiler} and ${runtime}`)

  const release = join(cache, digest)
  const installed = join(release, 'bun-engine')
  if (ready(installed)) return installed
  await mkdir(cache, { recursive: true })
  const staging = await mkdtemp(join(cache, 'download-'))
  try {
    const archive = join(staging, archiveName)
    execFileSync(
      'curl',
      [
        '-fsSL',
        '-o',
        archive,
        `https://github.com/onejs/bun-engine/releases/download/v${version}/${archiveName}`,
      ],
      { windowsHide: true },
    )
    const hash = createHash('sha256')
    for await (const chunk of createReadStream(archive)) hash.update(chunk)
    const actual = hash.digest('hex')
    if (actual !== digest)
      throw new Error(`bun-engine ${version} archive digest ${actual}`)
    if (relink) {
      await mkdir(join(staging, 'bun-engine'))
      execFileSync('tar', ['--zstd', '-xf', archive, '-C', join(staging, 'bun-engine')], {
        windowsHide: true,
      })
    } else {
      execFileSync('tar', ['-xzf', archive, '-C', staging], { windowsHide: true })
    }
    await rm(archive)
    if (!ready(join(staging, 'bun-engine')))
      throw new Error(
        relink
          ? `bun-engine ${version} relink kit must contain runtime.rsp`
          : `bun-engine ${version} archive must contain ${compiler} and ${runtime}`,
      )
    try {
      await renameRetrying(staging, release)
    } catch (error) {
      if (!ready(installed)) throw error
    }
    return installed
  } finally {
    await removeRetrying(staging, { recursive: true, force: true })
  }
}
