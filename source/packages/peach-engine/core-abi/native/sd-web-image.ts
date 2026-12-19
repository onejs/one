import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  mkdtempSync,
  readdirSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { join } from 'node:path'

const version = '5.21.7'
const archiveSha256 = '30a1452436e9e20d6aa85e0f31f23794064633c9b80e0af395fc55436db22add'

export async function sdWebImageInputs(output: string) {
  const release = `SDWebImage-${version}`
  const destination = join(output, release)
  if (!existsSync(destination)) {
    const response = await fetch(
      `https://codeload.github.com/SDWebImage/SDWebImage/tar.gz/refs/tags/${version}`,
      { signal: AbortSignal.timeout(30_000) },
    )
    if (!response.ok) throw new Error(`SDWebImage download failed: ${response.status}`)
    const bytes = Buffer.from(await response.arrayBuffer())
    if (createHash('sha256').update(bytes).digest('hex') !== archiveSha256)
      throw new Error(`SDWebImage ${version} source checksum mismatch`)
    const staging = mkdtempSync(join(output, 'sdwebimage-'))
    try {
      execFileSync('tar', ['-xz', '-C', staging], { input: bytes, windowsHide: true })
      renameSync(join(staging, release), destination)
    } finally {
      rmSync(staging, { recursive: true, force: true })
    }
  }

  const source = join(destination, 'SDWebImage')
  const includes = join(source, 'include')
  const moduleMap = join(includes, 'module.modulemap')
  writeFileSync(
    moduleMap,
    'module SDWebImage { umbrella header "SDWebImage/SDWebImage.h" export * }\n',
  )
  const directories = [join(source, 'Core'), join(source, 'Private')]
  return {
    sources: directories.flatMap((directory) =>
      readdirSync(directory)
        .filter((file) => file.endsWith('.m'))
        .map((file) => join(directory, file)),
    ),
    flags: ['-fobjc-arc', ...directories.map((directory) => '-I' + directory)],
    includes,
    manifest: join(source, 'Resources/PrivacyInfo.xcprivacy'),
    moduleMap,
  }
}
