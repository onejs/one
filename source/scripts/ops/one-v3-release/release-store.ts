import { createHash } from 'node:crypto'
import { link, mkdir, writeFile } from 'node:fs/promises'
import { basename, join } from 'node:path'
import { pathToFileURL } from 'node:url'
import { z } from 'zod'
import {
  loadBuilderR2Credentials,
  readR2Object,
  R2PreconditionFailed,
  uploadToR2,
} from '../../../packages/peach-engine/scripts/s3'
import { bunHostPrefix, releaseBucket as bucket } from './host-bun'

export { fetchBunHost, type BunHostPin } from './host-bun'
export const previewSite = 'https://one-docs-preview-9d2a.natewienert.workers.dev'
export const previewReleasePrefix = 'one-preview'
export const releaseStorePrefix = 'builder-cache/one-v3-release/v1'

export const sha256 = (bytes: Uint8Array) =>
  createHash('sha256').update(bytes).digest('hex')

const digest = z.string().regex(/^[a-f0-9]{64}$/)

export function previewExportPinKey(version: string) {
  return `contrast-exports/${version}/framework.json`
}

export const releasePin = z.object({
  format: z.literal(1),
  sourceCommit: z.string().regex(/^[0-9a-f]{40}$/),
  artifacts: z.array(
    z.object({ name: z.string(), size: z.number().int(), sha256: digest }),
  ),
  runtimes: z.array(z.object({ sdk: z.string(), fingerprint: digest, archive: digest })),
  peachControls: z.object({ sha256: digest }).optional(),
})

// pins/<commit>.json names every archive a store holds for that commit; a store writes it
// after those archives, so a reader that finds a pin finds what it names
export function releasePinFor(
  sourceCommit: string,
  artifacts: readonly { path: string; size: number; sha256: string }[],
  runtimes: readonly { sdk: string; fingerprint: string; archive: string }[],
  peachControls?: { sha256: string },
) {
  return JSON.stringify(
    releasePin.parse({
      format: 1,
      sourceCommit,
      artifacts: artifacts.map(({ path, size, sha256 }) => ({
        name: basename(path),
        size,
        sha256,
      })),
      runtimes: runtimes.map(({ sdk, fingerprint, archive }) => ({
        sdk,
        fingerprint,
        archive,
      })),
      ...(peachControls ? { peachControls } : {}),
    }),
  )
}

export async function stageLocalNativeRelease(
  root: string,
  ...pin: Parameters<typeof releasePinFor>
) {
  const [sourceCommit, artifacts] = pin
  const store = join(root, 'native-release')
  await mkdir(join(store, 'archives'), { recursive: true })
  for (const { path, sha256 } of artifacts)
    await link(join(root, path), join(store, 'archives', sha256 + '.tgz'))
  await mkdir(join(store, 'pins'))
  await writeFile(join(store, 'pins', sourceCommit + '.json'), releasePinFor(...pin))
  return pathToFileURL(store).href
}

export function openReleaseStore(prefix: string) {
  loadBuilderR2Credentials()
  return {
    async read(key: string) {
      return (await readR2Object(`${prefix}/${key}`, 60_000, bucket)) ?? undefined
    },
    // objects are immutable: a second writer of the same key keeps the first
    async write(key: string, body: Uint8Array, mime: string) {
      try {
        await uploadToR2(
          `${prefix}/${key}`,
          Buffer.from(body),
          mime,
          'private, max-age=31536000, immutable',
          true,
          bucket,
        )
      } catch (error) {
        if (!(error instanceof R2PreconditionFailed)) throw error
      }
    },
    async archive(digest: string) {
      const bytes = await readR2Object(`${prefix}/archives/${digest}.tgz`, 60_000, bucket)
      if (!bytes || sha256(bytes) !== digest)
        throw new Error(`Missing or invalid release archive ${digest}`)
      return bytes
    },
    async writeArchive(bytes: Uint8Array) {
      const digest = sha256(bytes)
      await this.write(`archives/${digest}.tgz`, bytes, 'application/gzip')
      return digest
    },
    async promote(key: string, value: string) {
      await uploadToR2(
        `${prefix}/${key}`,
        Buffer.from(value + '\n'),
        'text/plain; charset=utf-8',
        'private, no-cache',
        false,
        bucket,
      )
    },
  }
}

export function availableReleaseStore(prefix: string) {
  loadBuilderR2Credentials()
  if (process.env.R2_ENDPOINT && process.env.R2_ACCESS_KEY && process.env.R2_SECRET_KEY)
    return openReleaseStore(prefix)
}

export function openBunHostStore(fork: string) {
  // the host is ad-hoc signed, so macOS treats each new build as an unknown program.
  console.warn(
    'Before you pin a new macOS host: add its archive hash and CDHash (codesign -dvvv bun) to oneBunHosts and apply the Mac profiles. Until then macOS blocks it on Macs that keep ~/.cache/one on an external drive.',
  )
  return openReleaseStore(bunHostPrefix(fork))
}
