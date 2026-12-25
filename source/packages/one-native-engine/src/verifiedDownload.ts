import { type StdioOptions, spawn } from 'node:child_process'
import crypto from 'node:crypto'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import { pipeline } from 'node:stream/promises'
import zlib from 'node:zlib'
import { terminateProcessTree } from './process-group.ts'
import type { Writable } from 'node:stream'
import { removeRetryingSync, renameRetryingSync } from '@one/host-paths/files'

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
    try {
      fs.writeFileSync(lock, String(process.pid), { flag: 'wx' })
      break
    } catch (err) {
      if (!isErrnoCode(err, 'EEXIST')) throw err
      if (lockOwnerGone(lock)) {
        // serialize reapers so a late one cannot unlink the next installer's lock.
        await withRuntimeInstallLock(
          lock,
          async () => {
            if (lockOwnerGone(lock)) fs.rmSync(lock, { force: true })
          },
          signal,
        )
      } else await new Promise((resolve) => setTimeout(resolve, 250))
    }
  }
  try {
    return await install()
  } finally {
    fs.rmSync(lock, { force: true })
  }
}

// a lock file is a plain file so that a runtimes directory never lists it as an
// installed version. one whose owner died belongs to no installer
function lockOwnerGone(lock: string): boolean {
  try {
    process.kill(Number(fs.readFileSync(lock, 'utf8')), 0)
    return false
  } catch (err) {
    // EPERM: the owner lives under another user. ENOENT: it just released
    return !isErrnoCode(err, 'EPERM', 'ENOENT')
  }
}

export function isErrnoCode(err: unknown, ...codes: string[]): boolean {
  return err instanceof Error && 'code' in err && codes.includes(String(err.code))
}

class DownloadHttpError extends Error {
  readonly retryable: boolean
  constructor(status: number, statusText: string, url: string) {
    super(`download failed: ${status} ${statusText} (${url})`)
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

export async function downloadToFile(
  url: string,
  destPath: string,
  signal?: AbortSignal,
  headers?: Record<string, string>,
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
      let written = 0
      for (;;) {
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
      }
      await handle.close()
      handle = undefined
      if (!res.headers.get('content-encoding')) {
        const header = res.headers.get('content-length')
        const expected = header ? Number(header) : Number.NaN
        if (Number.isFinite(expected) && expected > 0 && written !== expected) {
          throw new Error(`incomplete download (${written}/${expected} bytes): ${url}`)
        }
      }
      signal?.throwIfAborted()
      fs.renameSync(tmp, destPath)
      completed = true
      return
    } catch (err) {
      if (handle) await handle.close().catch(() => {})
      if (reader && !completed) await reader.cancel().catch(() => {})
      try {
        fs.unlinkSync(tmp)
      } catch {}
      const message = err instanceof Error ? err.message : String(err)
      const proxyRefused =
        /\bproxy\b.*403|proxy refused to open a tunnel|host is not on the allow\s*list/i.test(
          message,
        )
      const nonRetryable =
        proxyRefused || (err instanceof DownloadHttpError && !err.retryable)
      if (signal?.aborted || nonRetryable || attempt === 4) throw err
      await waitRetryDelay(250 * attempt, signal)
    }
  }
}

/** keep an archive file at destPath whose sha256 is the expected digest, downloading
 *  it unless a verified copy is already there. a copy lands by rename only once it
 *  verifies, so concurrent callers each see a complete file or none. */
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
  const download = `${destPath}.${crypto.randomUUID()}.download`
  try {
    await downloadToFile(url, download, signal)
    const actual = await digestFile(download, 'sha256', 'hex', signal)
    if (actual !== sha256)
      throw new Error(
        `sha256 mismatch for ${label}: expected ${sha256}, actual ${actual}`,
      )
    fs.renameSync(download, destPath)
  } finally {
    fs.rmSync(download, { force: true })
  }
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
  extractZip?(archive: string, dir: string): Promise<void>
  // leading path components to drop, as `tar --strip-components`
  stripComponents?: number
  // names the artifact in errors
  label: string
}

/** download a .tar.gz, .tar.zst or .zip, refuse it unless its digest matches, unpack it beside
 *  destDir, and move it into place only once its marker file is there. several
 *  processes may install the same tree at once: each unpacks into its own
 *  staging dir and lands it by rename, so the tree in place is always one
 *  complete verified copy. */
export async function installVerifiedTarball(tarball: VerifiedTarball): Promise<void> {
  const { destDir, installedMarker, signal } = tarball
  const presentAtStart = fs.existsSync(path.join(destDir, installedMarker))
  await withRuntimeInstallLock(
    destDir,
    async () => {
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
  const downloadDir = fs.mkdtempSync(path.join(os.tmpdir(), 'runtime-delivery-download-'))
  const archivePath = localPath ?? path.join(downloadDir, 'archive')
  const tmpDir = fs.mkdtempSync(
    path.join(path.dirname(destDir), `.installing-${path.basename(destDir)}-`),
  )
  try {
    for (let attempt = 1; ; attempt++) {
      if (!localPath) await downloadToFile(url, archivePath, signal, headers)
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
    const { pathname } = new URL(url)
    if (pathname.endsWith('.zip'))
      await (tarball.extractZip ?? extractZip)(archivePath, tmpDir, signal)
    else
      await extractTarball(
        archivePath,
        pathname.endsWith('.tar.zst'),
        tmpDir,
        tarball.stripComponents ?? 0,
        signal,
      )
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
    removeRetryingSync(tmpDir, { recursive: true, force: true })
    fs.rmSync(downloadDir, { recursive: true, force: true })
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

async function extractTarball(
  tarPath: string,
  zstd: boolean,
  destDir: string,
  stripComponents: number,
  signal?: AbortSignal,
): Promise<void> {
  // tar run as root restores each file's owner, which many containers refuse
  const args = [zstd ? '-xf' : '-xzf', '-', '--no-same-owner']
  if (stripComponents > 0) args.push(`--strip-components=${stripComponents}`)
  // not every system tar reads zstd (macOS bsdtar does not), and archives packed
  // with a long-distance window need the decoder's window raised to match.
  if (zstd) {
    const decoder = zlib.createZstdDecompress({
      params: { [zlib.constants.ZSTD_d_windowLogMax]: 30 },
    })
    // consume archive padding before closing the decoder's pipe.
    await runExtractor('tar', ['--ignore-zeros', ...args], signal, {
      cwd: destDir,
      stdin: (stdin) =>
        pipeline(fs.createReadStream(tarPath), decoder, stdin, { signal }),
    })
    return
  }
  // windows tar can mangle non-ascii arguments; pass the archive by descriptor.
  const archive = fs.openSync(tarPath, 'r')
  try {
    await runExtractor('tar', args, signal, { cwd: destDir, stdin: archive })
  } finally {
    fs.closeSync(archive)
  }
}

async function runExtractor(
  command: string,
  args: string[],
  signal?: AbortSignal,
  input?: { cwd: string; stdin: number | ((stdin: Writable) => Promise<void>) },
): Promise<void> {
  signal?.throwIfAborted()
  const stdin = input?.stdin
  const stdio: StdioOptions = [
    typeof stdin === 'function' ? 'pipe' : (stdin ?? 'ignore'),
    'inherit',
    'pipe',
  ]
  const child = spawn(command, args, {
    cwd: input?.cwd,
    stdio,
    detached: process.platform !== 'win32',
    windowsHide: true,
  })
  let said = ''
  child.stderr?.on('data', (chunk: Buffer) => {
    process.stderr.write(chunk)
    said = (said + chunk.toString()).slice(-2000)
  })
  const fed = typeof stdin === 'function' && child.stdin ? stdin(child.stdin) : undefined
  // a broken feed ends the extractor's input; its own error is reported below.
  void fed?.catch(() => {})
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
    await fed
  } finally {
    signal?.removeEventListener('abort', abort)
    await stopping
  }
}
