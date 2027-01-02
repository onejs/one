import { execFileSync } from 'node:child_process'
import { chmodSync, existsSync } from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'
import { withKernelLock } from '../../../../scripts/lib/kernel-lock'
import { bunEngineRoot as resolveEngineRoot } from '../../../one-native-engine/src/bunEngine'
import { builderArchive } from '../../scripts/builder-archive'

const linuxVersion = '0.2.2-canary.desktop.20261128.1'
// linux/x64 builds from onejs/bun-engine@77b34b82 (Bun 1.5.0, matching Mac) + bun_embed_poll_fd,
// stored content-addressed by archive sha256 in private builder R2 (same pattern as Android).
const linuxX64Private = {
  host: '4af25f228d8fa04a141b6989fec487e53edd97aabcb3072c4aadd414dc4668fb',
  relink: '61013b91d706d0797784bbcb7f10596ff04cd270c1e0ec314c1a632c2c1db9fe',
} as const
const pins = {
  'linux/x64': {
    version: linuxVersion,
    digest: linuxX64Private.host,
  },
  'linux/arm64': {
    version: linuxVersion,
    digest: 'fa4c39a920cb5d5f83045fff7f3d2ee24402edfbdeeb887c0c99c98235bc9620',
  },
  'windows/x64': {
    version: '0.2.2-canary.desktop.20261127.1',
    digest: '3899d971506f6d189ec0e3ea7210a611d0e951d83ba1992b559a3ea9c7b3b22d',
  },
}
const relinkPins = {
  'linux/x64': {
    version: linuxVersion,
    digest: linuxX64Private.relink,
    relink: true,
  },
  'linux/arm64': {
    version: linuxVersion,
    digest: '5720636b51b7c33c1548d262221d01cc60c47917bd480f8ff32214a1197b4809',
    relink: true,
  },
}

const privateLinuxCache = () =>
  join(process.env.XDG_CACHE_HOME ?? join(homedir(), '.cache'), 'one/bun-engine/linux')

async function restoreLinuxX64Archive(
  key: string,
  ready: (directory: string) => boolean,
  executables: readonly string[] = [],
): Promise<string> {
  const output = join(privateLinuxCache(), key)
  return withKernelLock(output + '.lock', async () => {
    if (!ready(output)) {
      const archive = builderArchive('bun-engine', key, 'linux')
      if (!archive)
        throw new Error(
          `Linux x64 Bun engine archive ${key} requires builder R2 credentials`,
        )
      if (!(await archive.restore(output, ready)))
        throw new Error(
          `Linux x64 Bun engine archive ${key} is unpublished in builder R2`,
        )
    }
    // builderArchive extracts with --no-same-permissions, which drops +x on executables
    for (const rel of executables) chmodSync(join(output, rel), 0o755)
    return output
  })
}

export function bunEngineRoot(platform: keyof typeof pins) {
  if (platform === 'linux/x64') {
    const ready = (dir: string) =>
      existsSync(join(dir, 'bun')) && existsSync(join(dir, 'linux/x64/OneHost'))
    const explicit = process.env.ONE_BUN_ENGINE_DIR
    if (explicit) {
      if (ready(explicit)) return Promise.resolve(explicit)
      throw new Error('ONE_BUN_ENGINE_DIR must contain bun and linux/x64/OneHost')
    }
    return restoreLinuxX64Archive(linuxX64Private.host, ready, [
      'bun',
      'linux/x64/OneHost',
    ])
  }
  return resolveEngineRoot(platform, pins[platform])
}

export async function desktopHostCompiler(platform: keyof typeof pins) {
  const engine = await bunEngineRoot(platform)
  const windows = platform === 'windows/x64'
  const suffix = windows ? '.exe' : ''
  return (source: string, output: string, release: boolean) => {
    execFileSync(
      join(engine, 'bun' + suffix),
      [
        'build',
        join(source, 'run.ts'),
        '--compile',
        ...(windows ? ['--windows-hide-console'] : []),
        '--no-aot',
        ...(release
          ? ['--minify', '--no-compile-autoload-dotenv', '--no-compile-autoload-bunfig']
          : []),
        '--compile-executable-path=' + join(engine, platform, 'OneHost' + suffix),
        '--outfile=' + output,
      ],
      { cwd: windows ? source : undefined, stdio: 'inherit' },
    )
  }
}

// the release's objects and response files, for a host that links Bun into itself
export function bunEngineRelinkRoot(platform: keyof typeof relinkPins) {
  if (platform === 'linux/x64') {
    return restoreLinuxX64Archive(linuxX64Private.relink, (dir) =>
      existsSync(join(dir, 'runtime.rsp')),
    )
  }
  return resolveEngineRoot(platform, relinkPins[platform])
}
