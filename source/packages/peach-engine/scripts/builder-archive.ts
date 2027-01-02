import { execFile } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  lstatSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { availableParallelism, homedir } from 'node:os'
import { delimiter, dirname, join, posix, resolve, sep } from 'node:path'
import { promisify } from 'node:util'
import {
  downloadVerifiedFile,
  nativeReleaseOrigin,
} from '../../one-native-engine/src/verifiedDownload.ts'
import { withR2SingleFlight } from './native-artifact-request.ts'
import pins from './public-prebuilts.json' with { type: 'json' }
import {
  BUILDER_ARCHIVE_BUCKET,
  builderR2ReadOnly,
  listR2Objects,
  loadBuilderR2Credentials,
  readR2Object,
  readR2ObjectParallel,
  R2PreconditionFailed,
  r2ObjectExists,
  uploadToR2,
} from './s3.ts'

const publicPrebuilts: Record<string, string | undefined> = pins

const run = promisify(execFile)
const archiveSuffix = '.tar.gz'
const INLINE_TAR_MAX_BYTES = 8 * 1024 * 1024
type BuilderPlatform = 'macos' | 'android' | 'linux'

// avoid spawning tar + pigz thread pools for small plain-file cache publishes;
// falls back to tar for large (>8 MiB), symlinked, executable, or Node-host archives.
export async function packSmallTarGzInMemory(
  directory: string,
  files: readonly string[],
): Promise<Buffer | undefined> {
  if (typeof Bun === 'undefined' || typeof Bun.Archive !== 'function') return undefined
  const root = resolve(directory)
  const entries: Record<string, Buffer> = {}
  let totalBytes = 0
  let count = 0

  const visit = (fullPath: string, relPosix: string): boolean => {
    const st = lstatSync(fullPath)
    if (st.isDirectory()) {
      const children = readdirSync(fullPath).sort()
      if (children.length === 0 && relPosix && relPosix !== '.') return false
      for (const entry of children) {
        const childRel = relPosix && relPosix !== '.' ? `${relPosix}/${entry}` : entry
        if (!visit(join(fullPath, entry), childRel)) return false
      }
      return true
    }
    if (!st.isFile() || (st.mode & 0o111) !== 0) return false
    totalBytes += st.size
    if (totalBytes > INLINE_TAR_MAX_BYTES) return false
    if (relPosix in entries) return true
    const content = readFileSync(fullPath)
    if (content.length !== st.size) return false
    entries[relPosix] = content
    count++
    return true
  }

  for (const file of files) {
    const full = resolve(root, file)
    if (full !== root && !full.startsWith(root + sep)) return undefined
    const rel =
      full === root
        ? '.'
        : posix.normalize(full.slice(root.length + 1).replaceAll('\\', '/'))
    if (rel === '..' || rel.startsWith('../')) return undefined
    if (!visit(full, rel)) return undefined
  }
  if (count === 0) return undefined
  const archive = new Bun.Archive(entries, { compress: 'gzip', level: 1 })
  return Buffer.from(await archive.bytes())
}

export function gzipCompressProgram(level: 1 | 6 = 1, maxThreads = 8): string {
  const pathEnv = process.env.PATH ?? ''
  const candidates = [
    ...(pathEnv ? pathEnv.split(delimiter).map((dir: string) => join(dir, 'pigz')) : []),
    '/opt/homebrew/bin/pigz',
    '/usr/local/bin/pigz',
    '/usr/bin/pigz',
  ]
  const pigz = candidates.find((candidate: string) => candidate && existsSync(candidate))
  if (!pigz) return `gzip -${level}`
  const admitted = Number(process.env.TM_EXEC_CPU_CORES ?? process.env.JOBS)
  const threads = Math.min(
    maxThreads,
    Math.max(
      1,
      Number.isInteger(admitted) && admitted > 0 ? admitted : availableParallelism(),
    ),
  )
  return `${pigz} -${level} -p ${threads}`
}

function archivePrefix(component: string, platform: BuilderPlatform) {
  return `builder-cache/${platform}/v1/${component}/`
}

export async function listBuilderArchiveKeys(
  component: string,
  platform: BuilderPlatform = 'macos',
) {
  loadBuilderR2Credentials()
  const prefix = archivePrefix(component, platform)
  return (await listR2Objects(prefix, BUILDER_ARCHIVE_BUCKET))
    .filter(({ key }) => key.endsWith(archiveSuffix))
    .map(({ key }) => key.slice(prefix.length, -archiveSuffix.length))
}

// one host builds a key while the rest wait for its upload. main waits on CI and landing
// checks, so they take a build over from an agent's trial, and any Linux builder from a Mac.
export const archiveProducerPriority = () =>
  process.platform !== 'linux'
    ? -1
    : process.env.CI || process.env.CONTRAST_LAND_CHECK
      ? 1
      : 0

export function builderArchive(
  component: string,
  key: string,
  platform: BuilderPlatform = 'macos',
  inputs?: string,
) {
  const object = `${archivePrefix(component, platform)}${key}${archiveSuffix}`
  const filename = `${component}-${key}${archiveSuffix}`
  const digest = (bytes: Buffer) => createHash('sha256').update(bytes).digest()
  const fleet = loadBuilderR2Credentials()
  // without fleet credentials, the archives One's public build needs come from One's
  // public origin by the sha256 pinned here
  const pinned = publicPrebuilts[object]
  if (!fleet && !pinned) return undefined
  const readObject =
    component === 'bun-engine' ||
    component === 'swift-framework-products' ||
    component === 'swift-distribution-steps-v2' ||
    component === 'swift-distribution-wasm' ||
    component === 'swift-shards' ||
    component === 'swift-guest-engine-objects' ||
    component === 'swift-guest-skia'
      ? readR2ObjectParallel
      : readR2Object
  const read = async () => {
    const staged = inputs && join(inputs, filename)
    const bytes =
      staged && existsSync(staged)
        ? readFileSync(staged)
        : await readObject(object, 90_000, BUILDER_ARCHIVE_BUCKET)
    if (!bytes) return
    const archive = bytes.subarray(32)
    if (!digest(archive).equals(bytes.subarray(0, 32)))
      throw new Error(`invalid fleet archive digest: ${object}`)
    return bytes
  }
  const download = async () => {
    if (fleet) {
      const fromFleet = (await read())?.subarray(32)
      if (fromFleet || !pinned) return fromFleet
    }
    const file = join(homedir(), '.cache/one/prebuilts', pinned + '.tgz')
    mkdirSync(dirname(file), { recursive: true })
    await downloadVerifiedFile({
      url: `${nativeReleaseOrigin()}/archives/${pinned}.tgz`,
      destPath: file,
      sha256: pinned!,
      label: `${component} ${key.slice(0, 16)}`,
    })
    return readFileSync(file)
  }
  return {
    key: object,
    async stage(directory: string) {
      const bytes = await read()
      if (!bytes) return
      const file = join(directory, filename)
      writeFileSync(file, bytes, { mode: 0o600 })
      return file
    },
    download,
    produce<T>(
      checkReady: () => Promise<T | undefined>,
      build: (signal: AbortSignal) => Promise<T>,
      signal?: AbortSignal,
      onRemoteWait?: () => void,
      onBusy?: () => T,
      priority: number = archiveProducerPriority(),
    ) {
      return withR2SingleFlight({
        bucket: BUILDER_ARCHIVE_BUCKET,
        leaseKey: `builder-cache/leases/${component}/${key}.json`,
        label: `${component} ${key}`,
        timeoutMs: 90 * 60_000,
        priority,
        checkReady,
        build,
        signal,
        onRemoteWait,
        onBusy,
      })
    },
    waitIfLeased<T>(
      checkReady: () => Promise<T | undefined>,
      signal?: AbortSignal,
      priority?: number,
      onRemoteWait?: () => void,
    ): Promise<T | undefined> {
      return withR2SingleFlight<T | undefined>({
        bucket: BUILDER_ARCHIVE_BUCKET,
        leaseKey: `builder-cache/leases/${component}/${key}.json`,
        label: `${component} ${key}`,
        timeoutMs: 90 * 60_000,
        waitOnly: true,
        priority,
        onRemoteWait,
        checkReady,
        build: async () => undefined,
        signal,
      })
    },
    exists: () => r2ObjectExists(object, undefined, BUILDER_ARCHIVE_BUCKET),
    async restore(output: string, validate: (directory: string) => boolean) {
      const archive = await download()
      if (!archive) return false
      mkdirSync(dirname(output), { recursive: true })
      const stage = mkdtempSync(join(dirname(output), '.fleet-restore-'))
      try {
        const file = join(stage, 'archive.tar.gz')
        const contents = join(stage, 'contents')
        writeFileSync(file, archive)
        mkdirSync(contents)
        await run('tar', [
          '-xzf',
          file,
          '--no-same-owner',
          '--no-same-permissions',
          '-C',
          contents,
        ])
        if (!validate(contents)) throw new Error(`incomplete fleet archive: ${object}`)
        if (existsSync(output) && !validate(output))
          rmSync(output, { recursive: true, force: true })
        if (!existsSync(output)) renameSync(contents, output)
      } finally {
        rmSync(stage, { recursive: true, force: true })
      }
      console.error(`[build-cache] restored ${component} ${key.slice(0, 16)}`)
      return true
    },
    async publish(directory: string, files: readonly string[], maxThreads = 8) {
      if (builderR2ReadOnly()) return false
      let stage: string | undefined
      try {
        let bytes = await packSmallTarGzInMemory(directory, files)
        if (!bytes) {
          stage = mkdtempSync(join(dirname(directory), '.fleet-publish-'))
          const file = join(stage, 'archive.tar.gz')
          await run(
            'tar',
            [
              `--use-compress-program=${gzipCompressProgram(1, maxThreads)}`,
              '-cf',
              file,
              '-C',
              directory,
              '--',
              ...files,
            ],
            {
              env: { ...process.env, COPYFILE_DISABLE: '1' },
            },
          )
          bytes = readFileSync(file)
        }
        await uploadToR2(
          object,
          Buffer.concat([digest(bytes), bytes]),
          'application/octet-stream',
          'private, no-store',
          true,
          BUILDER_ARCHIVE_BUCKET,
        )
        console.error(`[build-cache] published ${component} ${key.slice(0, 16)}`)
        return true
      } catch (error) {
        if (!(error instanceof R2PreconditionFailed)) throw error
        return false
      } finally {
        if (stage) rmSync(stage, { recursive: true, force: true })
      }
    },
  }
}
