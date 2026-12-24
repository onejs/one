import { createHash } from 'node:crypto'
import { mkdir, writeFile } from 'node:fs/promises'
import { join, resolve } from 'node:path'
import { renderPowerShellInstallScript } from '../../site/features/install/installPowerShell'
import { compileOne } from '../../source/scripts/ops/one-v3-release/compile-one'

// a release of two versions as the public bucket holds it, and the installer a user pipes to iex
const [output, tarball, ...versions] = process.argv.slice(2)
if (!output || !tarball || !versions.length)
  throw new Error('usage: stage-cli.ts <output> <one.tgz> <version>...')
const release = resolve(output)
await mkdir(join(release, 'channels'), { recursive: true })
await Promise.all(
  versions.map(async (version) => {
    const file = await compileOne(join(release, version), 'bun-windows-x64', {
      tarball: resolve(tarball),
      version,
      channel: 'latest',
    })
    const digest = createHash('sha256').update(await Bun.file(file).bytes()).digest('hex')
    await writeFile(file + '.sha256', digest + '\n')
  }),
)
await writeFile(join(release, 'channels/latest'), versions.at(-1) + '\n')
await writeFile(
  join(release, 'install.ps1'),
  renderPowerShellInstallScript({
    origin: 'https://onestack.dev',
    cliOrigin: 'https://r2.peachsim.com/one-cli',
    channel: 'latest',
  }),
)
