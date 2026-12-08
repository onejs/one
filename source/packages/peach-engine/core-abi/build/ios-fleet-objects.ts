import { execFileSync } from 'node:child_process'
import { mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import {
  loadBuilderR2Credentials,
  R2PreconditionFailed,
  readR2Object,
  uploadToR2,
} from '../../scripts/s3'

const bucket = 'soot-cf-demo-files'
const artifacts =
  /(?:\.(?:a|o(?:\.d|\.inputs)?)|\.swiftmodule|\.swiftdoc|\.swiftsourceinfo|\.abi\.json|-Swift\.h)$/
const originFile = 'artifact-origin'

export function iosFleetObjects(directory: string, module: string, inputs: string) {
  loadBuilderR2Credentials()
  if (
    !process.env.R2_ENDPOINT ||
    !process.env.R2_ACCESS_KEY ||
    !process.env.R2_SECRET_KEY
  )
    return undefined
  const key = `builder-cache/one-ios/${module}/${inputs}.tar.gz`
  return {
    async restore() {
      const bytes = await readR2Object(key, 60_000, bucket)
      if (!bytes) return false
      const stage = mkdtempSync(join(directory, '.fleet-'))
      try {
        const archive = join(stage, 'objects.tar.gz')
        writeFileSync(archive, bytes)
        execFileSync('tar', ['-xzf', archive, '-C', directory])
        const origin = join(directory, originFile)
        const source = readFileSync(origin, 'utf8')
        if (source !== directory) {
          for (const name of readdirSync(directory).filter((file) =>
            file.endsWith('.o.d'),
          )) {
            const depfile = join(directory, name)
            writeFileSync(
              depfile,
              readFileSync(depfile, 'utf8').replaceAll(source + '/', directory + '/'),
            )
          }
        }
        rmSync(origin)
      } finally {
        rmSync(stage, { recursive: true, force: true })
      }
      console.log(`Fetched ${module} ${inputs} from the fleet cache`)
      return true
    },
    async publish() {
      const stage = mkdtempSync(join(directory, '.fleet-'))
      try {
        const files = readdirSync(directory, { withFileTypes: true })
          .filter((file) => file.isFile() && artifacts.test(file.name))
          .map((file) => file.name)
        const archive = join(stage, 'objects.tar.gz')
        writeFileSync(join(stage, originFile), directory)
        execFileSync('tar', [
          '-czf',
          archive,
          '-C',
          directory,
          ...files,
          '-C',
          stage,
          originFile,
        ])
        await uploadToR2(
          key,
          readFileSync(archive),
          'application/gzip',
          undefined,
          true,
          bucket,
        )
      } catch (error) {
        if (!(error instanceof R2PreconditionFailed))
          console.error(`Could not save ${module} to the fleet cache. ${String(error)}`)
      } finally {
        rmSync(stage, { recursive: true, force: true })
      }
    },
  }
}
