import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { existsSync, mkdtempSync, readFileSync, renameSync, rmSync } from 'node:fs'
import { join } from 'node:path'
import { storedModule } from './store'

const revision = 'cf6155963a6532c7b88e0cfa2b1d07595d6b6db6'
const sourceSHA256 = '12700cddab9849a0309d1a273953608f028ef8bdaeaceb541b1060e5e6bc150a'
export const posthogResources = [
  'PostHog_PostHog.bundle',
  'PostHog_PHPLCrashReporter.bundle',
]

export async function posthogIOSModule({
  sdkPath,
  target,
  jobs,
}: {
  sdkPath: string
  target: string
  jobs: number
}) {
  const swiftVersion = execFileSync('xcrun', ['swiftc', '--version'], {
    encoding: 'utf8',
    windowsHide: true,
  })
  const key = createHash('sha256')
    .update(revision)
    .update(target)
    .update(readFileSync(join(sdkPath, 'SDKSettings.json')))
    .update(swiftVersion.split('\n')[0] ?? swiftVersion)
    .update(readFileSync(new URL(import.meta.url)))
    .digest('hex')
    .slice(0, 16)
  return storedModule(
    'posthog-ios',
    key,
    ['swiftFlags', 'headers', 'objects', 'resources'],
    async (directory) => {
      const source = join(directory, 'posthog-ios-' + revision)
      if (!existsSync(source)) {
        const response = await fetch(
          `https://codeload.github.com/PostHog/posthog-ios/tar.gz/${revision}`,
          { signal: AbortSignal.timeout(30_000) },
        )
        if (!response.ok)
          throw new Error(`PostHog iOS download failed: ${response.status}`)
        const bytes = Buffer.from(await response.arrayBuffer())
        if (createHash('sha256').update(bytes).digest('hex') !== sourceSHA256)
          throw new Error('PostHog iOS source checksum mismatch')
        const staging = mkdtempSync(join(directory, 'source-'))
        try {
          execFileSync('tar', ['-xz', '-C', staging], { input: bytes, windowsHide: true })
          renameSync(join(staging, 'posthog-ios-' + revision), source)
        } finally {
          rmSync(staging, { recursive: true, force: true })
        }
      }
      const swift = [
        '-u',
        'SDKROOT',
        'xcrun',
        'swift',
        'build',
        '--package-path',
        source,
        '--scratch-path',
        join(directory, 'build'),
        '--triple',
        target,
        '--sdk',
        sdkPath,
        '--configuration',
        'release',
        '--disable-automatic-resolution',
      ]
      execFileSync('env', [...swift, '--target', 'PostHog', '--jobs', String(jobs)], {
        stdio: 'inherit',
        windowsHide: true,
      })
      const products = execFileSync('env', [...swift, '--show-bin-path'], {
        encoding: 'utf8',
        windowsHide: true,
      }).trim()
      const architecture = target.replace(/ios[\d.]+/, 'ios')
      return {
        swiftFlags: ['-I', products],
        headers: [join(products, 'PostHog.swiftmodule', architecture + '.swiftmodule')],
        objects: ['PostHog.o', 'phlibwebp.o', 'PHPLCrashReporter.o'].map((file) =>
          join(products, file),
        ),
        resources: posthogResources.map((file) => join(products, file)),
      }
    },
  )
}
