import { execFileSync } from 'node:child_process'
import {
  mkdtempDisposableSync,
  readdirSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { join } from 'node:path'
import { gzipCompressProgram } from '../../scripts/builder-archive'
import {
  listR2Objects,
  loadBuilderR2Credentials,
  R2PreconditionFailed,
  readR2Object,
  uploadToR2,
} from '../../scripts/s3'

const bucket = 'soot-cf-demo-files'
const artifacts =
  /(?:\.(?:a|o(?:\.d|\.inputs)?)|\.swiftmodule|\.swiftinterface|\.swiftdoc|\.swiftsourceinfo|\.abi\.json|-Swift\.h)$/
const originFile = 'artifact-origin'

export function iosFleetObjects(directory: string, module: string, inputs: string) {
  loadBuilderR2Credentials()
  if (
    !process.env.R2_ENDPOINT ||
    !process.env.R2_ACCESS_KEY ||
    !process.env.R2_SECRET_KEY
  )
    return undefined
  const prefix = `builder-cache/one-ios/${module}/`
  const key = (input: string) => `${prefix}${input}.tar.gz`
  async function restore(directory: string, inputs: string) {
    const bytes = await readR2Object(key(inputs), 60_000, bucket)
    if (!bytes) return false
    using stage = mkdtempDisposableSync(join(directory, '.fleet-'))
    const archive = join(stage.path, 'objects.tar.gz')
    writeFileSync(archive, bytes)
    execFileSync('tar', ['-xzf', archive, '-C', directory], { windowsHide: true })
    const origin = join(directory, originFile)
    const source = readFileSync(origin, 'utf8')
    if (source !== directory) {
      for (const name of readdirSync(directory).filter((file) => file.endsWith('.o.d'))) {
        const depfile = join(directory, name)
        writeFileSync(
          depfile,
          readFileSync(depfile, 'utf8').replaceAll(source + '/', directory + '/'),
        )
      }
    }
    rmSync(origin)
    console.log(`Fetched ${module} ${inputs} from the fleet cache`)
    return true
  }
  return {
    // a different build can only supply candidates for dependency checks.
    async restoreSibling(target: string) {
      const [latest] = (await listR2Objects(prefix, bucket))
        .filter(({ key }) => /^[a-f0-9]{16}\.tar\.gz$/.test(key.slice(prefix.length)))
        .sort((a, b) => b.lastModified.localeCompare(a.lastModified))
      if (!latest) return false
      const prior = latest.key.slice(prefix.length, -'.tar.gz'.length)
      return restore(target, prior)
    },
    restore: () => restore(directory, inputs),
    async publish(objects?: string[]) {
      using stage = mkdtempDisposableSync(join(directory, '.fleet-'))
      try {
        const files =
          objects?.flatMap((object) => [object, object + '.d', object + '.inputs']) ??
          readdirSync(directory, { withFileTypes: true })
            .filter((file) => file.isFile() && artifacts.test(file.name))
            .map((file) => file.name)
        const archive = join(stage.path, 'objects.tar.gz')
        writeFileSync(join(stage.path, originFile), directory)
        execFileSync(
          'tar',
          [
            `--use-compress-program=${gzipCompressProgram(6, 3)}`,
            '-cf',
            archive,
            '-C',
            directory,
            ...files,
            '-C',
            stage.path,
            originFile,
          ],
          { windowsHide: true },
        )
        await uploadToR2(
          key(inputs),
          readFileSync(archive),
          'application/gzip',
          undefined,
          true,
          bucket,
        )
      } catch (error) {
        if (!(error instanceof R2PreconditionFailed))
          console.error(`Could not save ${module} to the fleet cache. ${String(error)}`)
      }
    },
  }
}
