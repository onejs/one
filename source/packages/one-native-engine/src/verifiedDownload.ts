import { spawn } from 'node:child_process'
import crypto from 'node:crypto'
import fs from 'node:fs'
import { rename } from 'node:fs/promises'
import path from 'node:path'
import { pipeline } from 'node:stream/promises'
import { Worker } from 'node:worker_threads'
// relative, because CI's Bun setup runs this file before any package is installed
import {
  errorCode,
  heldRenameCodes,
  removeRetrying,
  removeRetryingSync,
  renameRetryingSync,
  retrying,
  storeLockOwner,
  storeLockOwnerLives,
  takeStoreLock,
} from '../../one-bundler/src/hostFiles.ts'
import { terminateProcessTree } from './process-group.ts'

// sha256-verified downloads and the per-tree install lock shared by the native
// toolchain installer and the runtime delivery of thin CLIs

export const nativeReleasePrefix = 'one-native'

// One's public downloads by sha256: release pins, runtimes and the prebuilt build inputs
export function nativeReleaseOrigin() {
  return (
    process.env.ONE_NATIVE_ORIGIN || `https://r2.peachsim.com/${nativeReleasePrefix}`
  ).replace(/\/$/, '')
}

export async function withRuntimeInstallLock<T>(
  destDir: string,
  install: () => Promise<T>,
  signal?: AbortSignal,
): Promise<T> {
  fs.mkdirSync(path.dirname(destDir), { recursive: true })
  // one installer per tree at a time: a second process waits for the first and
  // then finds the tree in place instead of downloading it again
  const lock = `${destDir}.lock`
  for (;;) {
    signal?.throwIfAborted()
    const owner = storeLockOwner(lock)
    if (owner === undefined) {
      if (takeStoreLock(lock)) break
    } else if (!storeLockOwnerLives(owner)) {
      // serialize reapers so a late one cannot unlink the next installer's lock
      await withRuntimeInstallLock(
        lock,
        async () => {
          if (storeLockOwner(lock) === owner) removeRetryingSync(lock, { force: true })
        },
        signal,
      )
      continue
    }
    await new Promise((resolve) => setTimeout(resolve, 250))
  }
  try {
    return await install()
  } finally {
    removeRetryingSync(lock, { force: true })
  }
}

export function isErrnoCode(err: unknown, ...codes: string[]): boolean {
  return codes.includes(String(errorCode(err)))
}

/** the server answered, but not with the file. */
export class DownloadHttpError extends Error {
  readonly status: number
  readonly retryable: boolean
  constructor(status: number, statusText: string, url: string) {
    super(`download failed: ${status} ${statusText} (${url})`)
    this.status = status
    this.retryable = status < 400 || status >= 500 || status === 408 || status === 429
  }
}

/** the server could not be reached, or the connection broke off. */
export class DownloadConnectionError extends Error {}

function connectionFailed(url: string, signal?: AbortSignal) {
  return (err: unknown): never => {
    if (signal?.aborted) throw err
    const message = err instanceof Error ? err.message : String(err)
    const host = new URL(url).host
    throw new DownloadConnectionError(
      message.includes(host) ? message : `download from ${host} failed: ${message}`,
      { cause: err },
    )
  }
}

const STALLED_MS = 30_000

/** fetch, given up once the server sends nothing for 30 seconds. only the wait for
 *  bytes counts, so a caller may take its time with the ones it has. */
export async function fetchUnlessStalled(
  url: string,
  init: RequestInit = {},
  stalledMs = STALLED_MS,
): Promise<Response> {
  const stalled = new AbortController()
  const signal = init.signal
    ? AbortSignal.any([init.signal, stalled.signal])
    : stalled.signal
  const waitForServer = async <T>(answer: Promise<T>): Promise<T> => {
    const timer = setTimeout(
      () =>
        stalled.abort(
          new DownloadConnectionError(
            `${new URL(url).host} sent nothing for ${stalledMs / 1000} seconds`,
          ),
        ),
      stalledMs,
    )
    try {
      return await answer
    } finally {
      clearTimeout(timer)
    }
  }
  const response = await waitForServer(fetch(url, { ...init, signal }))
  if (!response.body) return response
  const reader = response.body.getReader()
  const body = new ReadableStream<Uint8Array>(
    {
      async pull(controller) {
        const { done, value } = await waitForServer(reader.read())
        if (done) controller.close()
        else controller.enqueue(value)
      },
      cancel: (reason) => reader.cancel(reason),
    },
    { highWaterMark: 0 },
  )
  return new Response(body, response)
}

async function waitRetryDelay(ms: number, signal?: AbortSignal): Promise<void> {
  signal?.throwIfAborted()
  await new Promise<void>((resolve, reject) => {
    const onAbort = () => {
      clearTimeout(timer)
      const reason: unknown = signal?.reason
      reject(
        reason instanceof Error
          ? reason
          : new Error('Download canceled', { cause: reason }),
      )
    }
    const timer = setTimeout(() => {
      signal?.removeEventListener('abort', onAbort)
      resolve()
    }, ms)
    signal?.addEventListener('abort', onAbort, { once: true })
  })
}

function publishDownload(file: string, dest: string, signal?: AbortSignal) {
  return retrying(
    () => {
      signal?.throwIfAborted()
      return rename(file, dest)
    },
    (ms) => waitRetryDelay(ms, signal),
    heldRenameCodes,
  )
}

export async function downloadToFile(
  url: string,
  destPath: string,
  signal?: AbortSignal,
  headers?: Record<string, string>,
  /** told of each try's own file and its bytes so far. each piece waits for `pace`. */
  follower?: {
    started?(file: string): void
    wrote?(written: number): void
    pace?(): Promise<void>
    /** what to call the file when a slow download says how far it is. */
    label?: string
  },
): Promise<void> {
  fs.mkdirSync(path.dirname(destPath), { recursive: true })
  const tmp = `${destPath}.partial`
  for (let attempt = 1; attempt <= 4; attempt++) {
    signal?.throwIfAborted()
    let reader: ReadableStreamDefaultReader<Uint8Array> | undefined
    let handle: fs.promises.FileHandle | undefined
    let completed = false
    try {
      const res = await fetchUnlessStalled(url, { signal, headers }).catch(
        connectionFailed(url, signal),
      )
      if (!res.ok || !res.body) {
        throw new DownloadHttpError(res.status, res.statusText, url)
      }
      reader = res.body.getReader()
      handle = await fs.promises.open(tmp, 'w')
      follower?.started?.(tmp)
      let written = 0
      const total = res.headers.get('content-encoding')
        ? 0
        : Number(res.headers.get('content-length'))
      let told = Date.now()
      for (;;) {
        await follower?.pace?.()
        signal?.throwIfAborted()
        const { done, value } = await reader.read().catch(connectionFailed(url, signal))
        if (done) break
        let offset = 0
        while (offset < value.byteLength) {
          const { bytesWritten } = await handle.write(
            value,
            offset,
            value.byteLength - offset,
          )
          offset += bytesWritten
        }
        written += value.byteLength
        follower?.wrote?.(written)
        if (follower?.label && total && Date.now() - told >= 10_000) {
          told = Date.now()
          const mb = (bytes: number) => Math.round(bytes / 1e6)
          process.stderr.write(
            `  ${follower.label}: ${mb(written)} of ${mb(total)} MB downloaded\n`,
          )
        }
      }
      await handle.close()
      handle = undefined
      if (total && written !== total)
        throw new Error(`incomplete download (${written}/${total} bytes): ${url}`)
      completed = true
      await publishDownload(tmp, destPath, signal)
      return
    } catch (err) {
      if (handle) await handle.close().catch(() => {})
      if (reader && !completed) await reader.cancel().catch(() => {})
      await removeRetrying(tmp, { force: true })
      if (completed || signal?.aborted) throw err
      const message = err instanceof Error ? err.message : String(err)
      const proxyRefused =
        /\bproxy\b.*403|proxy refused to open a tunnel|host is not on the allow\s*list/i.test(
          message,
        )
      const nonRetryable =
        proxyRefused || (err instanceof DownloadHttpError && !err.retryable)
      if (nonRetryable || attempt === 4) throw err
      // a server that answers with an error is often back within seconds
      const wait =
        err instanceof DownloadHttpError ? 1000 * 3 ** (attempt - 1) : 250 * attempt
      await waitRetryDelay(wait, signal)
    }
  }
}

/** keep an archive file at destPath whose sha256 is the expected digest, downloading
 *  it unless a verified copy is already there. a copy lands by rename only once it
 *  verifies, and a concurrent caller waits for the first one's copy. */
export async function downloadVerifiedFile({
  url,
  destPath,
  sha256,
  label,
  signal,
}: {
  url: string
  destPath: string
  sha256: string
  label: string
  signal?: AbortSignal
}): Promise<void> {
  if (await hasVerifiedFile(destPath, sha256, signal)) return
  await withRuntimeInstallLock(
    destPath,
    async () => {
      if (await hasVerifiedFile(destPath, sha256, signal)) return
      const download = `${destPath}.${crypto.randomUUID()}.download`
      try {
        await downloadToFile(url, download, signal)
        const actual = await digestFile(download, 'sha256', 'hex', signal)
        if (actual !== sha256)
          throw new Error(
            `sha256 mismatch for ${label}: expected ${sha256}, actual ${actual}`,
          )
        await publishDownload(download, destPath, signal)
      } finally {
        await removeRetrying(download, { force: true })
      }
    },
    signal,
  )
}

export async function hasVerifiedFile(
  file: string,
  sha256: string,
  signal?: AbortSignal,
) {
  return (
    fs.existsSync(file) && (await digestFile(file, 'sha256', 'hex', signal)) === sha256
  )
}

export async function digestFile(
  filePath: string,
  algorithm: 'sha256' | 'sha512',
  encoding: 'hex' | 'base64',
  signal?: AbortSignal,
): Promise<string> {
  const hash = crypto.createHash(algorithm)
  await pipeline(fs.createReadStream(filePath), hash, { signal })
  return hash.digest(encoding)
}

export interface VerifiedTarball {
  signal?: AbortSignal
  url: string
  headers?: Record<string, string>
  // an immutable archive shipped by the caller, verified against the same digest
  localPath?: string
  // the archive's expected digest, in whichever form its publisher records it
  digest: { algorithm: 'sha256' | 'sha512'; encoding: 'hex' | 'base64'; value: string }
  destDir: string
  // a file the unpacked tree must contain, relative to destDir
  installedMarker: string
  // completes the unpacked tree at its staging dir
  prepare?(dir: string): Promise<void>
  // throws unless the unpacked tree, at the staging dir it is passed, may land
  verify?(dir: string): void | Promise<void>
  // check again under the lock before downloading, and before exchanging a damaged tree.
  // an exchange that answers false leaves the tree to be moved aside.
  repair?: { intact?(): boolean; exchange(staged: string): boolean | void }
  extractZip?(archive: string, dir: string): Promise<void>
  // leading path components to drop, as `tar --strip-components`
  stripComponents?: number
  // names the artifact in errors
  label: string
  // awaited before each piece of the download, for one that can come after others
  pace?(): Promise<void>
}

/** download a .tar.gz, .tar.zst or .zip, unpack it beside destDir, refuse it unless its digest
 *  matches, and move it into place only once its marker file is there. a tar unpacks while
 *  it arrives; tar keeps names and links inside its directory, whatever the bytes. several
 *  processes may install the same tree at once: each unpacks into its own
 *  staging dir and lands it by rename, so the tree in place is always one
 *  complete verified copy. */
export async function installVerifiedTarball(tarball: VerifiedTarball): Promise<void> {
  const { destDir, installedMarker, signal } = tarball
  const presentAtStart = fs.existsSync(path.join(destDir, installedMarker))
  await withRuntimeInstallLock(
    destDir,
    async () => {
      if (tarball.repair?.intact?.()) return
      if (!presentAtStart && fs.existsSync(path.join(destDir, installedMarker))) {
        await tarball.verify?.(destDir)
        return
      }
      await installVerifiedTarballLocked(tarball, presentAtStart)
    },
    signal,
  )
}

async function installVerifiedTarballLocked(
  tarball: VerifiedTarball,
  presentAtStart: boolean,
): Promise<void> {
  const { url, headers, digest, destDir, installedMarker, label, localPath, signal } =
    tarball
  signal?.throwIfAborted()
  const parent = path.dirname(destDir)
  const stagingPrefix = `.installing-${path.basename(destDir)}-`
  // this process holds the tree's lock, so another staging dir belongs to an install
  // that ended early. mkdtemp adds six characters.
  for (const name of fs.readdirSync(parent))
    if (name.startsWith(stagingPrefix) && name.length === stagingPrefix.length + 6)
      await removeRetrying(path.join(parent, name), { recursive: true, force: true })
  const staging = fs.mkdtempSync(path.join(parent, stagingPrefix))
  const archivePath = localPath ?? path.join(staging, 'archive')
  const { pathname } = new URL(url)
  const zip = tarball.extractZip !== undefined || pathname.endsWith('.zip')
  // each try unpacks as it downloads, into a directory of its own.
  const unpackings: TarballUnpacking[] = []
  const follower = {
    started(file: string) {
      void unpackings.at(-1)?.stop()
      const unpacking = unpackTarball(file, {
        directory: fs.mkdtempSync(path.join(staging, 'tree-')),
        zstd: pathname.endsWith('.tar.zst'),
        stripComponents: tarball.stripComponents ?? 0,
      })
      // reported once the archive proves to be the declared one.
      unpacking.done.catch(() => {})
      unpackings.push(unpacking)
    },
    wrote: (written: number) => unpackings.at(-1)?.wrote(written),
    pace: tarball.pace,
    label,
  }
  const stop = () => {
    for (const unpacking of unpackings) void unpacking.stop()
  }
  signal?.addEventListener('abort', stop, { once: true })
  try {
    for (let attempt = 1; ; attempt++) {
      if (!localPath)
        await downloadToFile(
          url,
          archivePath,
          signal,
          headers,
          zip ? { pace: tarball.pace, label } : follower,
        )
      const actual = await digestFile(
        archivePath,
        digest.algorithm,
        digest.encoding,
        signal,
      )
      if (actual === digest.value) break
      if (localPath || attempt >= 2) {
        throw new Error(
          `${digest.algorithm} mismatch for ${label}: expected ${digest.value}, actual ${actual}`,
        )
      }
    }
    let tmpDir: string
    if (zip) {
      tmpDir = fs.mkdtempSync(path.join(staging, 'tree-'))
      await (tarball.extractZip ?? extractZip)(archivePath, tmpDir, signal)
    } else {
      if (localPath) follower.started(archivePath)
      const unpacking = unpackings.at(-1)!
      unpacking.wrote(fs.statSync(archivePath).size, true)
      await unpacking.done.catch((error: unknown) => {
        signal?.throwIfAborted()
        throw error
      })
      tmpDir = unpacking.directory
    }
    await tarball.prepare?.(tmpDir)
    signal?.throwIfAborted()
    if (!fs.existsSync(path.join(tmpDir, installedMarker))) {
      throw new Error(`extracted tarball for ${label} is missing ${installedMarker}`)
    }
    await tarball.verify?.(tmpDir)
    signal?.throwIfAborted()
    try {
      renameRetryingSync(tmpDir, destDir)
    } catch (err) {
      if (!isErrnoCode(err, 'ENOTEMPTY', 'EEXIST')) throw err
      // another installer landed the same verified tree while this one
      // downloaded. its processes may already be running from it, so moving it
      // aside would pull files out from under them: keep it.
      if (!presentAtStart && fs.existsSync(path.join(destDir, installedMarker))) {
        await tarball.verify?.(destDir)
        return
      }
      const { repair } = tarball
      if (repair && (repair.intact?.() || repair.exchange(tmpDir) !== false)) return
      // replace the existing tree (a forced reinstall, or a broken one) by moving
      // it aside first. if another installer lands its verified copy in between,
      // that copy has the same digest, so keep it.
      const aside = `${tmpDir}-replaced`
      try {
        renameRetryingSync(destDir, aside)
      } catch (moveErr) {
        if (!isErrnoCode(moveErr, 'ENOENT')) throw moveErr
      }
      try {
        renameRetryingSync(tmpDir, destDir)
      } catch (landErr) {
        if (
          !isErrnoCode(landErr, 'ENOTEMPTY', 'EEXIST') ||
          !fs.existsSync(path.join(destDir, installedMarker))
        ) {
          throw landErr
        }
        await tarball.verify?.(destDir)
      } finally {
        removeRetryingSync(aside, { recursive: true, force: true })
      }
    }
  } finally {
    signal?.removeEventListener('abort', stop)
    await Promise.all(unpackings.map((unpacking) => unpacking.stop()))
    removeRetryingSync(staging, { recursive: true, force: true })
  }
}

function extractZip(
  zipPath: string,
  destDir: string,
  signal?: AbortSignal,
): Promise<void> {
  // ditto preserves the app signature.
  // runner-toolchain-platform: darwin
  return runExtractor('ditto', ['-x', '-k', zipPath, destDir], signal)
}

const UNPACK_WORKER = `
const { spawn } = require('node:child_process')
const fs = require('node:fs')
const { Readable } = require('node:stream')
const { pipeline } = require('node:stream/promises')
const { promisify } = require('node:util')
const { parentPort, workerData } = require('node:worker_threads')
const zlib = require('node:zlib')
const { fd, zstd, directory, stripComponents } = workerData
let written = 0
let complete = false
let wake = () => {}
parentPort.on('message', (grown) => {
  written = grown.written
  complete = grown.complete
  wake()
})
const read = promisify(fs.read)
async function* contents() {
  for (let at = 0; ; ) {
    if (at < written) {
      const chunk = Buffer.allocUnsafe(Math.min(written - at, 1 << 20))
      const { bytesRead } = await read(fd, chunk, 0, chunk.length, at)
      if (!bytesRead) throw new Error('the archive is shorter than its download')
      at += bytesRead
      yield chunk.subarray(0, bytesRead)
    } else if (complete) return
    else await new Promise((resolve) => (wake = resolve))
  }
}
// tar run as root restores each file's owner, which many containers refuse
const args = [zstd ? '-xf' : '-xzf', '-', '--no-same-owner']
if (stripComponents > 0) args.push('--strip-components=' + stripComponents)
// consume archive padding before closing the decoder's pipe
if (zstd) args.unshift('--ignore-zeros')
const tar = spawn('tar', args, { cwd: directory, stdio: ['pipe', 'ignore', 'pipe'], windowsHide: true })
let said = ''
tar.stderr.on('data', (chunk) => {
  said = (said + chunk).slice(-2000)
})
// not every system tar reads zstd (macOS bsdtar does not), and archives packed
// with a long-distance window need the decoder's window raised to match.
const decoder = zstd && zlib.createZstdDecompress({
  params: { [zlib.constants.ZSTD_d_windowLogMax]: 30 },
})
const fed = pipeline([Readable.from(contents()), decoder, tar.stdin].filter(Boolean)).then(
  () => {},
  (error) => error.message,
)
tar.on('error', (error) => parentPort.postMessage({ failure: error.message }))
tar.on('close', async (code, endedBy) => {
  const failure = code === 0 && zstd ? await fed : undefined
  parentPort.postMessage({ closed: { code, endedBy, said, failure } })
})
parentPort.postMessage({ pid: tar.pid })
`

type UnpackMessage = {
  pid?: number
  failure?: string
  closed?: {
    code: number | null
    endedBy: NodeJS.Signals | null
    said: string
    failure?: string
  }
}

interface TarballUnpacking {
  directory: string
  /** the archive holds this many bytes so far, and no more once it is complete. */
  wrote(written: number, complete?: boolean): void
  done: Promise<void>
  /** end tar if it still runs, and wait until it writes nothing more. */
  stop(): Promise<void>
}

/** unpack a .tar.gz or .tar.zst into `directory` while it still downloads, on a thread of
 *  its own: a first open unpacks gigabytes while its own thread prepares the app. */
function unpackTarball(
  archive: string,
  options: { directory: string; zstd: boolean; stripComponents: number },
): TarballUnpacking {
  // a finished download is renamed, so the thread reads the file opened here.
  const fd = fs.openSync(archive, 'r')
  const worker = new Worker(UNPACK_WORKER, {
    eval: true,
    // node reads the source as a module when the parent's own flags ask for that.
    execArgv: [],
    workerData: { fd, ...options },
  })
  let pid: number | undefined
  let stopped = false
  const end = () => {
    if (pid === undefined) return
    try {
      process.kill(pid, 'SIGKILL')
    } catch {
      // tar exited by itself; its close message is on the way
      pid = undefined
    }
  }
  const done = new Promise<void>((resolve, reject) => {
    worker.on('message', (message: UnpackMessage) => {
      if (message.pid !== undefined) {
        pid = message.pid
        if (stopped) end()
      }
      const { closed } = message
      if (message.failure) reject(new Error(message.failure))
      if (!closed) return
      pid = undefined
      const { code, endedBy, said, failure } = closed
      if (said) process.stderr.write(said)
      if (code === 0 && !failure) resolve()
      else if (code === 0) reject(new Error(failure))
      else {
        const ended = endedBy ? `was stopped by ${endedBy}` : `exited with code ${code}`
        const why = said.trim().split(/\r?\n/)[0]
        reject(
          Object.assign(new Error(`tar ${ended}${why ? `: ${why}` : ''}`), {
            cmd: 'tar',
            status: code,
            signal: endedBy,
          }),
        )
      }
    })
    worker.on('error', reject)
    worker.on('exit', () => reject(new Error(`unpacking ${archive} ended early`)))
  })
  const settled = done.then(
    () => {},
    () => {},
  )
  const closed = settled.then(async () => {
    await worker.terminate()
    fs.closeSync(fd)
  })
  return {
    directory: options.directory,
    wrote: (written, complete = false) => worker.postMessage({ written, complete }),
    done,
    stop: () => {
      stopped = true
      end()
      return closed
    },
  }
}

async function runExtractor(
  command: string,
  args: string[],
  signal?: AbortSignal,
): Promise<void> {
  signal?.throwIfAborted()
  const child = spawn(command, args, {
    stdio: ['ignore', 'inherit', 'pipe'],
    detached: process.platform !== 'win32',
    windowsHide: true,
  })
  let said = ''
  child.stderr?.on('data', (chunk: Buffer) => {
    process.stderr.write(chunk)
    said = (said + chunk.toString()).slice(-2000)
  })
  let stopping: Promise<void> | undefined
  const abort = () => {
    stopping ??= terminateProcessTree(child)
    // the finally below owns completion, including descendants that re-group.
    void stopping.catch(() => {})
  }
  try {
    await new Promise<void>((resolve, reject) => {
      let failure: Error | undefined
      child.on('error', (error) => {
        failure = error
      })
      child.on('close', (code, endedBy) => {
        if (signal?.aborted) {
          const reason: unknown = signal.reason
          reject(
            reason instanceof Error
              ? reason
              : new Error('Extraction canceled', { cause: reason }),
          )
        } else if (failure) reject(failure)
        else if (code === 0) resolve()
        else {
          const ended = endedBy ? `was stopped by ${endedBy}` : `exited with code ${code}`
          const why = said.trim().split(/\r?\n/)[0]
          reject(
            Object.assign(new Error(`${command} ${ended}${why ? `: ${why}` : ''}`), {
              cmd: command,
              status: code,
              signal: endedBy,
            }),
          )
        }
      })
      signal?.addEventListener('abort', abort, { once: true })
      if (signal?.aborted) abort()
    })
  } finally {
    signal?.removeEventListener('abort', abort)
    await stopping
  }
}
