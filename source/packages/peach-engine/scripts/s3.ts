// minimal S3v4-signed upload for R2 — no external deps
import { createHash, createHmac } from 'node:crypto'
import { readFileSync } from 'node:fs'
import { request as httpRequest } from 'node:http'
import { request as httpsRequest } from 'node:https'
import { homedir } from 'node:os'
import { join } from 'node:path'
import { promisify } from 'node:util'
import {
  brotliCompress,
  brotliDecompress,
  brotliDecompressSync,
  constants as zlibConstants,
  gunzip,
  gunzipSync,
} from 'node:zlib'

const brotliCompressAsync = promisify(brotliCompress)
const brotliDecompressAsync = promisify(brotliDecompress)
const gunzipAsync = promisify(gunzip)

// default CDN compression: Brotli Q6 on compressible whole-file payloads >= 512 B under
// the public `native/` CDN prefix (every reader goes through Cloudflare edge or fetch()).
// Other prefixes (e.g. runtimes/manifest.json, peach-pages/promoting-client.json) are read
// via Cloudflare Worker R2 bindings that return raw stored bytes without decoding
// Content-Encoding, so they stay raw unless a caller passes contentEncoding explicitly.
const AUTO_COMPRESS_MIN_BYTES = 512
const UNCOMPRESSIBLE_KEY =
  /\.(?:gz|tgz|zst|br|zip|webp|png|jpe?g|gif|avif|woff2|mp4|mov|m4v|mp3|aac|ogg|ipa|apk|car|dmg|icns|pdf|jar|picu\d+|dyld|pack|pfs)$/i
const UNCOMPRESSIBLE_MIME = new Set([
  'application/gzip',
  'application/x-gzip',
  'application/zstd',
  'application/zip',
  'application/x-zip-compressed',
  'font/woff2',
])
const TEXT_MIME =
  /^(?:text\/|application\/(?:json|javascript|xml|x-ndjson)|image\/svg\+xml)/

function isAutoCompressible(
  key: string,
  contentType: string,
  size: number,
  bucket?: string,
): boolean {
  if (bucket !== undefined) return false
  if (!key.startsWith('native/')) return false
  if (size < AUTO_COMPRESS_MIN_BYTES) return false
  if (UNCOMPRESSIBLE_KEY.test(key)) return false
  const mime = contentType.split(';')[0]?.trim().toLowerCase() ?? ''
  if (UNCOMPRESSIBLE_MIME.has(mime)) return false
  if (
    (mime.startsWith('image/') && mime !== 'image/svg+xml') ||
    mime.startsWith('video/') ||
    mime.startsWith('audio/')
  )
    return false
  return true
}

async function prepareR2Payload(
  key: string,
  body: Buffer,
  contentType: string,
  contentEncoding?: string,
  bucket?: string,
): Promise<{
  payload: Buffer
  encoding: string | undefined
  decode: () => Buffer
}> {
  if (contentEncoding === 'identity') {
    return { payload: body, encoding: undefined, decode: () => body }
  }
  if (contentEncoding !== undefined) {
    if (contentEncoding !== 'br' && contentEncoding !== 'gzip')
      throw new TypeError('R2 content encoding must be br, gzip or identity')
    return {
      payload: body,
      encoding: contentEncoding,
      decode: () =>
        contentEncoding === 'br' ? brotliDecompressSync(body) : gunzipSync(body),
    }
  }
  if (!isAutoCompressible(key, contentType, body.length, bucket)) {
    return { payload: body, encoding: undefined, decode: () => body }
  }
  const mime = contentType.split(';')[0]?.trim().toLowerCase() ?? ''
  const compressed = await brotliCompressAsync(body, {
    params: {
      [zlibConstants.BROTLI_PARAM_QUALITY]: 6,
      [zlibConstants.BROTLI_PARAM_MODE]: TEXT_MIME.test(mime)
        ? zlibConstants.BROTLI_MODE_TEXT
        : zlibConstants.BROTLI_MODE_GENERIC,
      [zlibConstants.BROTLI_PARAM_SIZE_HINT]: body.length,
    },
  })
  if (compressed.length < body.length) {
    return { payload: compressed, encoding: 'br', decode: () => body }
  }
  return { payload: body, encoding: undefined, decode: () => body }
}

export const BUILDER_ARCHIVE_BUCKET = 'soot-cf-demo-files'

function hmacSha256(key: Buffer | string, data: string): Buffer {
  return createHmac('sha256', key).update(data).digest()
}

function sha256(data: Buffer | string): string {
  return createHash('sha256').update(data).digest('hex')
}

// sigv4 signs the rfc 3986 encoding, which also escapes the !'()* that
// encodeURIComponent leaves bare
function encodeKeyPath(key: string): string {
  return key
    .split('/')
    .map((part) =>
      encodeURIComponent(part).replace(
        /[!'()*]/g,
        (char) => `%${char.charCodeAt(0).toString(16).toUpperCase()}`,
      ),
    )
    .join('/')
}

function decodeXmlText(value: string): string {
  return value
    .replace(/&amp;/g, '&')
    .replace(/&lt;/g, '<')
    .replace(/&gt;/g, '>')
    .replace(/&quot;/g, '"')
    .replace(/&apos;/g, "'")
}

function getConfig(bucket?: string) {
  const useArchive =
    bucket === BUILDER_ARCHIVE_BUCKET &&
    Boolean(process.env.R2_ARCHIVE_ACCESS_KEY && process.env.R2_ARCHIVE_SECRET_KEY)
  return {
    endpoint: process.env.R2_ENDPOINT || '',
    bucket: process.env.R2_BUCKET || 'sootbean-files',
    accessKey:
      (useArchive ? process.env.R2_ARCHIVE_ACCESS_KEY : process.env.R2_ACCESS_KEY) || '',
    secretKey:
      (useArchive ? process.env.R2_ARCHIVE_SECRET_KEY : process.env.R2_SECRET_KEY) || '',
    sessionToken:
      (useArchive
        ? process.env.R2_ARCHIVE_SESSION_TOKEN
        : process.env.R2_SESSION_TOKEN) || '',
    region: 'auto',
  }
}

const BUILDER_R2_KEYS = ['R2_ENDPOINT', 'R2_ACCESS_KEY', 'R2_SECRET_KEY'] as const
const OPTIONAL_BUILDER_R2_KEYS = [
  'R2_SESSION_TOKEN',
  'R2_READ_ONLY',
  'R2_ARCHIVE_ACCESS_KEY',
  'R2_ARCHIVE_SECRET_KEY',
  'R2_ARCHIVE_SESSION_TOKEN',
] as const
// Team Machine windows and remote jobs do not pass the parent environment, so every fleet
// builder keeps the three credentials here, beast included.
const BUILDER_R2_ENV = join(homedir(), '.team-machine/native-capture-drainer/r2.env')

export function loadBuilderR2Credentials() {
  if (BUILDER_R2_KEYS.every((key) => process.env[key])) return true
  let text: string
  try {
    text = readFileSync(BUILDER_R2_ENV, 'utf8')
  } catch {
    return false
  }
  for (const line of text.split('\n')) {
    const match = line.match(/^\s*(?:export\s+)?([A-Z0-9_]+)\s*=\s*(.*?)\s*$/)
    if (!match) continue
    const key = match[1]
    if (
      !key ||
      (!BUILDER_R2_KEYS.some((name) => name === key) &&
        !OPTIONAL_BUILDER_R2_KEYS.some((name) => name === key)) ||
      process.env[key]
    )
      continue
    const value = (match[2] ?? '').replace(/^(['"])(.*)\1$/, '$2')
    if (value) process.env[key] = value
  }
  return BUILDER_R2_KEYS.every((key) => process.env[key])
}

// a rented builder holds a credential that only reads: it restores what the fleet
// published and builds the rest itself, taking no lease and publishing nothing
export function builderR2ReadOnly() {
  loadBuilderR2Credentials()
  return process.env.R2_READ_ONLY === '1'
}

export function requireR2Config(bucket?: string) {
  loadBuilderR2Credentials()
  const config = getConfig(bucket)
  if (!config.endpoint || !config.accessKey || !config.secretKey) {
    throw new Error('missing R2 credentials (R2_ENDPOINT, R2_ACCESS_KEY, R2_SECRET_KEY)')
  }
  return config
}

function signR2Request(
  method: string,
  path: string,
  query: string,
  body: Buffer | string,
  extraHeaders: Record<string, string> = {},
): Record<string, string> {
  const config = requireR2Config(path.split('/')[1])
  const now = new Date()
  const date = now
    .toISOString()
    .replace(/[-:]/g, '')
    .replace(/\.\d+Z/, 'Z')
  const dateShort = date.slice(0, 8)
  const scope = `${dateShort}/${config.region}/s3/aws4_request`
  const payloadHash = sha256(body)
  const headers: Record<string, string> = {
    ...extraHeaders,
    host: new URL(config.endpoint).host,
    'x-amz-content-sha256': payloadHash,
    'x-amz-date': date,
    ...(config.sessionToken ? { 'x-amz-security-token': config.sessionToken } : {}),
  }

  const headerKeys = Object.keys(headers).sort()
  const canonicalHeaders = headerKeys
    .map((key) => `${key.toLowerCase()}:${headers[key]}\n`)
    .join('')
  const signedHeaderStr = headerKeys.map((key) => key.toLowerCase()).join(';')
  const sortedQuery = query ? query.split('&').sort().join('&') : ''
  const canonicalRequest = [
    method,
    path,
    sortedQuery,
    canonicalHeaders,
    signedHeaderStr,
    payloadHash,
  ].join('\n')
  const stringToSign = ['AWS4-HMAC-SHA256', date, scope, sha256(canonicalRequest)].join(
    '\n',
  )

  const kDate = hmacSha256(`AWS4${config.secretKey}`, dateShort)
  const kRegion = hmacSha256(kDate, config.region)
  const kService = hmacSha256(kRegion, 's3')
  const kSigning = hmacSha256(kService, 'aws4_request')
  const signature = hmacSha256(kSigning, stringToSign).toString('hex')

  return {
    ...headers,
    Authorization: `AWS4-HMAC-SHA256 Credential=${config.accessKey}/${scope}, SignedHeaders=${signedHeaderStr}, Signature=${signature}`,
  }
}

export class R2PreconditionFailed extends Error {}
/** an immutable key already holds other bytes. */
export class R2ImmutableConflict extends Error {}

// an r2 internal error can last longer than a few seconds, and one failed put or
// get fails a whole release or gate, so retries back off for about a minute in total.
const r2Attempts = 6
const r2BackoffMs = (attempt: number) => 2000 * 2 ** attempt

// keep workflow binary handoffs inside R2 instead of downloading and
// uploading the same bytes through a runner. the destination retains metadata.
export async function copyR2Object(source: string, destination: string, bucket?: string) {
  const config = requireR2Config()
  const targetBucket = bucket ?? config.bucket
  const path = `/${targetBucket}/${encodeKeyPath(destination)}`
  for (let attempt = 0; ; attempt++) {
    const last = attempt === r2Attempts - 1
    const headers = signR2Request('PUT', path, '', '', {
      'x-amz-copy-source': `/${targetBucket}/${encodeKeyPath(source)}`,
      'x-amz-metadata-directive': 'COPY',
    })
    let response: Response
    try {
      response = await fetch(`${config.endpoint}${path}`, {
        method: 'PUT',
        headers,
        signal: AbortSignal.timeout(180_000),
      })
    } catch (error) {
      if (last) throw error
      await new Promise((resolve) => setTimeout(resolve, r2BackoffMs(attempt)))
      continue
    }
    // s3 can return an error inside an http 200 copy response.
    const result = await response.text()
    if (response.ok && /<CopyObjectResult[\s>]/.test(result)) return
    const retryable = response.status === 429 || response.status >= 500 || response.ok
    if (retryable && !last) {
      await new Promise((resolve) => setTimeout(resolve, r2BackoffMs(attempt)))
      continue
    }
    throw new Error(`R2 copy failed (${response.status}): ${result}`)
  }
}

/**
 * copies an unchanged immutable object inside R2 when the source holds the
 * expected encoding and the destination does not conflict. returns false when
 * the caller should fall back to downloading and uploading via uploadToR2Immutable.
 */
export async function copyR2ObjectImmutable(
  source: string,
  destination: string,
  expectedContentEncoding?: string,
  bucket?: string,
): Promise<boolean> {
  const sourceMeta = await headR2Object(source, 5000, bucket)
  if (sourceMeta === null) return false
  if (
    expectedContentEncoding !== undefined &&
    (sourceMeta.contentEncoding ?? undefined) !== expectedContentEncoding
  )
    return false
  const destMeta = await headR2Object(destination, 5000, bucket)
  if (destMeta !== null) {
    return Boolean(
      sourceMeta.etag &&
      destMeta.etag === sourceMeta.etag &&
      destMeta.contentEncoding === sourceMeta.contentEncoding,
    )
  }
  await copyR2Object(source, destination, bucket)
  return true
}

export async function uploadToR2(
  key: string,
  body: Buffer,
  contentType: string,
  cacheControl?: string,
  condition: boolean | { etag: string } = false,
  bucket?: string,
  contentEncoding?: string,
  timeoutMs = 300_000,
  signal?: AbortSignal,
  onEtag?: (etag: string | null) => void,
): Promise<string> {
  // a native image is read by every host, so an address only its builder's bridge answers is a 404
  if (key.startsWith('native/') && key.endsWith('.json')) {
    let text = (contentEncoding === 'br' ? brotliDecompressSync(body) : body).toString()
    // an escaped quote is text inside a value, such as a url in a header's comment.
    const local =
      /(?<!\\)"(?:\/__peach\/|https?:\/\/(?:[^"/]*\.)?(?:localhost|127\.0\.0\.1)[:/])[^"]*"/g
    const bundled = new Set<string>()
    const family = /^native\/ios-rn\/[^/]+\/[^/]+\/(ios-rn|turbo)\.json$/.exec(key)?.[1]
    if (family && text.search(local) !== -1) {
      const record = JSON.parse(text)
      const entries =
        family === 'turbo'
          ? [record]
          : [record.metadata?.expoSwift, record.metadata?.turbo]
      // the Expo launcher origin is an app setting in both copies of the identity.
      for (const entry of entries) {
        const plist = entry?.nativeAppIdentity?.infoPlist
        const launcher = plist?.DEV_CLIENT_DEFAULT_LAUNCHER_URL
        const origin = typeof launcher === 'string' && URL.parse(launcher)?.origin
        if (origin && (launcher === origin || launcher === origin + '/'))
          delete plist.DEV_CLIENT_DEFAULT_LAUNCHER_URL
      }
      text = JSON.stringify(record)
      if (family === 'ios-rn' && Array.isArray(record.assets))
        for (const asset of record.assets)
          if (typeof asset?.path === 'string') bundled.add('/' + asset.path)
    }
    for (const [url] of text.matchAll(local))
      if (!bundled.has(url.slice(1, -1)))
        throw new Error(`${key} names a file on the machine that built it: ${url}`)
  }
  const { payload, encoding, decode } = await prepareR2Payload(
    key,
    body,
    contentType,
    contentEncoding,
    bucket,
  )
  const config = requireR2Config(bucket)

  const method = 'PUT'
  const path = `/${bucket ?? config.bucket}/${encodeKeyPath(key)}`
  const now = new Date()
  const date = now
    .toISOString()
    .replace(/[-:]/g, '')
    .replace(/\.\d+Z/, 'Z')
  const dateShort = date.slice(0, 8)
  const scope = `${dateShort}/${config.region}/s3/aws4_request`
  const payloadHash = sha256(payload)
  const host = new URL(config.endpoint).host

  const headers: Record<string, string> = {
    // signed, so it must be sent verbatim on the request below too
    ...(cacheControl ? { 'cache-control': cacheControl } : {}),
    ...(encoding ? { 'content-encoding': encoding } : {}),
    ...(condition === true ? { 'if-none-match': '*' } : {}),
    ...(typeof condition === 'object' ? { 'if-match': condition.etag } : {}),
    'content-type': contentType,
    host,
    'x-amz-content-sha256': payloadHash,
    'x-amz-date': date,
    ...(config.sessionToken ? { 'x-amz-security-token': config.sessionToken } : {}),
  }

  const headerKeys = Object.keys(headers).sort()
  const canonicalHeaders = headerKeys.map((k) => `${k}:${headers[k]}\n`).join('')
  const signedHeaderStr = headerKeys.join(';')

  const canonicalRequest = [
    method,
    path,
    '',
    canonicalHeaders,
    signedHeaderStr,
    payloadHash,
  ].join('\n')
  const stringToSign = ['AWS4-HMAC-SHA256', date, scope, sha256(canonicalRequest)].join(
    '\n',
  )

  const kDate = hmacSha256(`AWS4${config.secretKey}`, dateShort)
  const kRegion = hmacSha256(kDate, config.region)
  const kService = hmacSha256(kRegion, 's3')
  const kSigning = hmacSha256(kService, 'aws4_request')
  const signature = hmacSha256(kSigning, stringToSign).toString('hex')

  const authHeader = `AWS4-HMAC-SHA256 Credential=${config.accessKey}/${scope}, SignedHeaders=${signedHeaderStr}, Signature=${signature}`

  // a batch upload is dozens of multi-megabyte PUTs over one connection pool and
  // R2 drops one every so often ("socket connection was closed unexpectedly").
  // callers upload in a concurrent map and abandon the whole batch on the first
  // rejection, so one dropped socket costs every upload that had succeeded. the
  // request is idempotent (content-addressed key, same bytes), so retry it.
  let uncertain = false
  for (let attempt = 0; ; attempt++) {
    signal?.throwIfAborted()
    const timeout = AbortSignal.timeout(timeoutMs)
    let response: Response
    try {
      response = await fetch(`${config.endpoint}${path}`, {
        method,
        headers: {
          ...headers,
          Authorization: authHeader,
        },
        body: new Uint8Array(
          payload.buffer,
          payload.byteOffset,
          payload.byteLength,
        ) as BodyInit,
        signal: signal ? AbortSignal.any([signal, timeout]) : timeout,
      })
    } catch (error) {
      signal?.throwIfAborted()
      if (attempt === r2Attempts - 1) throw error
      uncertain = true
      await new Promise((resolve) => setTimeout(resolve, r2BackoffMs(attempt)))
      continue
    }
    if (response.ok) {
      onEtag?.(response.headers.get('etag'))
      return r2PublicUrl(key)
    }
    // a conditional upload may have reached R2 before a 5xx or connection
    // failure. only accept a later precondition failure if the stored bytes
    // prove that this exact immutable write completed.
    if (condition && uncertain && response.status === 412) {
      const text = await response.text()
      const existing = await readR2ObjectWithMetadata(
        key,
        r2BodyDeadlineMs(30_000, payload.length),
        bucket,
      )
      if (
        existing?.bytes.equals(decode()) &&
        (existing.contentEncoding ?? undefined) === encoding
      ) {
        onEtag?.(existing.etag)
        return r2PublicUrl(key)
      }
      throw new R2PreconditionFailed(`R2 upload failed (${response.status}): ${text}`)
    }
    if (attempt < r2Attempts - 1 && (response.status === 429 || response.status >= 500)) {
      await response.arrayBuffer()
      uncertain = true
      await new Promise((resolve) => setTimeout(resolve, r2BackoffMs(attempt)))
      continue
    }
    const text = await response.text()
    if (condition && response.status === 412)
      throw new R2PreconditionFailed(`R2 upload failed (${response.status}): ${text}`)
    throw new Error(`R2 upload failed (${response.status}): ${text}`)
  }
}

// a published key never changes: an existing key must already hold these exact bytes
export async function uploadToR2Immutable(
  key: string,
  body: Buffer,
  contentType: string,
  contentEncoding?: string,
  options: {
    bucket?: string
    cacheControl?: string
    // a catalog input is content-addressed. entry files belong to the first completed publish.
    repair?:
      | { marker: string; claim?: (existing: Buffer) => boolean | Promise<boolean> }
      | 'verified-input'
    // caller already proved the key is absent (e.g. via listR2Objects or headR2Object)
    skipHead?: boolean
    signal?: AbortSignal
  } = {},
): Promise<string> {
  // destructuring a bare bucket name would silently select the public bucket.
  if (!options || typeof options !== 'object' || Array.isArray(options))
    throw new TypeError('Pass R2 upload options as { bucket, cacheControl }')
  const { bucket, cacheControl = 'public, max-age=31536000', repair, skipHead } = options
  const { payload, encoding, decode } = await prepareR2Payload(
    key,
    body,
    contentType,
    contentEncoding,
    bucket,
  )
  const resolvedEncoding = encoding ?? 'identity'
  const put = (condition: true | { etag: string }) =>
    uploadToR2(
      key,
      payload,
      contentType,
      cacheControl,
      condition,
      bucket,
      resolvedEncoding,
      undefined,
      options.signal,
    )
  // check HEAD first ($0.36/M) unless the caller already proved the key absent:
  // a conditional PUT returning 412 still bills as Class A PutObject ($4.50/M).
  let tryConditionalPut = Boolean(skipHead)
  if (!tryConditionalPut) {
    const head = await headR2Object(key, undefined, bucket, options.signal)
    if (head === null) {
      tryConditionalPut = true
    } else if (
      (head.contentEncoding ?? undefined) === encoding &&
      head.etag === `"${createHash('md5').update(payload).digest('hex')}"`
    ) {
      return r2PublicUrl(key)
    }
  }
  if (tryConditionalPut) {
    try {
      return await put(true)
    } catch (error) {
      if (!(error instanceof R2PreconditionFailed)) throw error
    }
  }
  const readbackTimeoutMs = r2BodyDeadlineMs(30_000, payload.length)
  const existing = await readR2ObjectWithMetadata(
    key,
    readbackTimeoutMs,
    bucket,
    options.signal,
  )
  if (existing === null) return put(true)
  const expected = decode()
  const existingDecoded =
    encoding === 'br' &&
    existing.contentEncoding !== 'br' &&
    existing.bytes[0] === 0x1f &&
    existing.bytes[1] === 0x8b
      ? gunzipSync(existing.bytes)
      : existing.bytes
  const canRepair = async () => {
    if (!repair) return false
    if (repair === 'verified-input') return true
    if (repair.claim && !(await repair.claim(existingDecoded))) return false
    return !(await headR2Object(repair.marker, undefined, bucket, options.signal))
  }
  if (existingDecoded.equals(expected)) {
    if ((existing.contentEncoding ?? undefined) === encoding) return r2PublicUrl(key)
  } else if (!(await canRepair())) {
    throw new R2ImmutableConflict(
      `${key} already holds different bytes: refusing to overwrite`,
    )
  }
  // a retry can outlive the lease that observed these bytes.
  if (!existing.etag) throw new Error(`${key} has no ETag for replacement`)
  try {
    return await put({ etag: existing.etag })
  } catch (error) {
    if (!(error instanceof R2PreconditionFailed)) throw error
    const winner = await readR2ObjectWithMetadata(
      key,
      readbackTimeoutMs,
      bucket,
      options.signal,
    )
    if (
      winner?.bytes.equals(expected) &&
      (winner.contentEncoding ?? undefined) === encoding
    )
      return r2PublicUrl(key)
    throw error
  }
}

export function r2PublicUrl(key: string): string {
  // the cloudflare custom domain adds CORP + CORS; the bare pub-*.r2.dev URL
  // lacks those headers and fails under COEP=require-corp on peachsim.com.
  const publicBase = process.env.R2_PUBLIC_URL || 'https://r2.peachsim.com'
  return `${publicBase}/${key}`
}

export async function readR2Object(
  key: string,
  timeoutMs = 5000,
  bucket?: string,
): Promise<Buffer | null> {
  return (await readR2ObjectWithMetadata(key, timeoutMs, bucket))?.bytes ?? null
}

const PARALLEL_R2_MIN_BYTES = 32 * 1024 * 1024
const PARALLEL_R2_CHUNK_BYTES = 16 * 1024 * 1024
const PARALLEL_R2_CONCURRENCY = 8
const R2_MIN_BODY_BYTES_PER_SEC = 512 * 1024
const R2_MAX_BODY_DEADLINE_MS = 300_000

// keep short idle stalls distinct from whole-body deadlines so large immutable
// readbacks complete at realistic throughput while throttled sockets still retry.
function r2BodyDeadlineMs(timeoutMs: number, contentLength: number | null): number {
  // R2 sends a gzipped object without its length. the stall check still ends a dead socket.
  if (contentLength === null) return R2_MAX_BODY_DEADLINE_MS
  if (contentLength <= 0) return timeoutMs
  const stallMs = Math.min(timeoutMs, 25_000)
  const sized = stallMs + Math.ceil((contentLength / R2_MIN_BODY_BYTES_PER_SEC) * 1000)
  return Math.max(timeoutMs, Math.min(R2_MAX_BODY_DEADLINE_MS, sized))
}

// raw byte-range GET over node:https/http so neither Bun nor Node auto-decompresses
// partial gzip slices (Node 24 undici fetch auto-gunzips 206 responses).
function fetchRawR2Range(
  endpointUrl: URL,
  path: string,
  key: string,
  start: number,
  raw: Buffer,
  etag: string | null,
  stallMs: number,
  deadlineMs: number,
): Promise<boolean> {
  const target = raw.subarray(start, start + PARALLEL_R2_CHUNK_BYTES)
  const expected = target.length
  const end = start + expected - 1
  const requester = endpointUrl.protocol === 'http:' ? httpRequest : httpsRequest
  return new Promise((resolve, reject) => {
    const extra: Record<string, string> = { range: `bytes=${start}-${end}` }
    if (etag) extra['if-match'] = etag
    const headers = signR2Request('GET', path, '', '', extra)
    let settled = false
    let received = 0
    const finish = (result: Error | boolean) => {
      if (settled) return
      settled = true
      clearTimeout(timer)
      clearTimeout(deadlineTimer)
      if (typeof result === 'boolean') resolve(result)
      else reject(result)
    }
    const req = requester(
      {
        hostname: endpointUrl.hostname,
        port: endpointUrl.port || undefined,
        path,
        method: 'GET',
        headers,
        family: endpointUrl.hostname.includes(':') ? undefined : 4,
      },
      (res) => {
        const status = res.statusCode ?? 0
        if (
          status !== 206 ||
          res.headers['content-range'] !== `bytes ${start}-${end}/${raw.length}`
        ) {
          res.destroy()
          // retrying a stale etag or an unsupported range cannot recover this offset.
          finish(
            status === 200 || status === 206 || status === 412
              ? false
              : new Error(`R2 range download for ${key} returned HTTP ${status}`),
          )
          return
        }
        res.on('data', (chunk: Buffer) => {
          if (settled) return
          timer.refresh()
          if (received + chunk.length <= expected) target.set(chunk, received)
          received += chunk.length
        })
        res.on('end', () => {
          finish(
            received === expected
              ? true
              : new Error(`R2 range for ${key} returned ${received}/${expected} bytes`),
          )
        })
        res.on('error', finish)
      },
    )
    const timer = setTimeout(() => {
      const error = new Error(
        `R2 range download for ${key} stalled for ${stallMs}ms (${received}/${expected} bytes)`,
      )
      req.destroy(error)
      finish(error)
    }, stallMs)
    const deadlineTimer = setTimeout(() => {
      const error = new Error(
        `R2 range download for ${key} exceeded ${deadlineMs}ms (${received}/${expected} bytes)`,
      )
      req.destroy(error)
      finish(error)
    }, deadlineMs)
    req.on('error', finish)
    req.end()
  })
}

export async function readR2ObjectParallel(
  key: string,
  timeoutMs = 180_000,
  bucket?: string,
): Promise<Buffer | null> {
  const head = await headR2Object(key, Math.min(timeoutMs, 30_000), bucket)
  if (!head) return null
  const contentLength = head.contentLength
  const encoding = head.contentEncoding?.toLowerCase() ?? null
  if (
    !contentLength ||
    contentLength < PARALLEL_R2_MIN_BYTES ||
    head.acceptRanges !== 'bytes' ||
    (encoding !== null && encoding !== 'gzip' && encoding !== 'br')
  ) {
    return readR2Object(key, timeoutMs, bucket)
  }

  const config = requireR2Config()
  const endpointUrl = new URL(config.endpoint)
  const path = `/${bucket ?? config.bucket}/${encodeKeyPath(key)}`
  const stallMs = Math.min(timeoutMs, 25_000)
  const chunkDeadlineMs = Math.min(timeoutMs, 60_000)
  const raw = Buffer.allocUnsafe(contentLength)
  const ranges = Math.ceil(contentLength / PARALLEL_R2_CHUNK_BYTES)
  let next = 0
  let failed = false
  const workers = Array.from(
    { length: Math.min(PARALLEL_R2_CONCURRENCY, ranges) },
    async () => {
      while (!failed && next < ranges) {
        const start = next++ * PARALLEL_R2_CHUNK_BYTES
        for (let attempt = 0; !failed; attempt++) {
          try {
            const filled = await fetchRawR2Range(
              endpointUrl,
              path,
              key,
              start,
              raw,
              head.etag,
              stallMs,
              chunkDeadlineMs,
            )
            if (!filled) failed = true
            break
          } catch {
            if (attempt === r2Attempts - 1) failed = true
            else if (!failed) await waitForR2Retry(r2BackoffMs(attempt))
          }
        }
      }
    },
  )
  await Promise.all(workers)
  if (failed) return readR2Object(key, timeoutMs, bucket)
  return encoding === 'gzip'
    ? gunzipAsync(raw)
    : encoding === 'br'
      ? brotliDecompressAsync(raw)
      : raw
}

export function headR2Object(
  key: string,
  timeoutMs = 5000,
  bucket?: string,
  signal?: AbortSignal,
) {
  return requestR2Object('HEAD', key, timeoutMs, bucket, signal)
}

export async function r2ObjectExists(
  key: string,
  timeoutMs = 5000,
  bucket?: string,
): Promise<boolean> {
  return (await headR2Object(key, timeoutMs, bucket)) !== null
}

export function readR2ObjectWithMetadata(
  key: string,
  timeoutMs = 5000,
  bucket?: string,
  signal?: AbortSignal,
) {
  return requestR2Object('GET', key, timeoutMs, bucket, signal)
}

function waitForR2Retry(ms: number, signal?: AbortSignal): Promise<void> {
  if (signal?.aborted) return Promise.reject(signal.reason)
  return new Promise((resolve, reject) => {
    const onAbort = () => {
      clearTimeout(timer)
      reject(signal!.reason)
    }
    const timer = setTimeout(() => {
      signal?.removeEventListener('abort', onAbort)
      resolve()
    }, ms)
    signal?.addEventListener('abort', onAbort, { once: true })
  })
}

async function requestR2(options: {
  method: 'GET' | 'HEAD'
  path: string
  query?: string
  label: string
  timeoutMs: number
  allowNotFound?: boolean
  signal?: AbortSignal
}): Promise<{
  bytes: Buffer
  lastModified: string | null
  contentEncoding: string | null
  contentLength?: number | null
  acceptRanges?: string | null
  etag: string | null
} | null> {
  const {
    method,
    path,
    query = '',
    label,
    timeoutMs,
    allowNotFound = false,
    signal,
  } = options
  const config = requireR2Config()
  const url = `${config.endpoint}${path}${query ? `?${query}` : ''}`

  for (let attempt = 0; ; attempt++) {
    signal?.throwIfAborted()
    const last = attempt === r2Attempts - 1
    const headers = signR2Request(method, path, query, '')
    const controller = new AbortController()
    const onCallerAbort = () => controller.abort(signal!.reason)
    signal?.addEventListener('abort', onCallerAbort, { once: true })
    // cap header and per-chunk stall wait so callers passing a large budget
    // (e.g. 180s in binary-archive.ts) retry a half-open R2 socket in 25s instead of hanging 3m.
    const stallMs = Math.min(timeoutMs, 25_000)
    let received = 0
    const stalled = () =>
      controller.abort(
        new DOMException(
          `R2 request for ${label} made no progress for ${stallMs}ms (${received} bytes received)`,
          'TimeoutError',
        ),
      )
    let timer = setTimeout(stalled, stallMs)
    let deadlineTimer: ReturnType<typeof setTimeout> | undefined
    let reader: ReadableStreamDefaultReader<Uint8Array> | undefined
    let retryable = true
    try {
      const response = await fetch(url, { method, headers, signal: controller.signal })
      retryable = response.ok || response.status === 429 || response.status >= 500
      if (allowNotFound && response.status === 404) {
        await response.body?.cancel()
        return null
      }
      if (!response.ok) {
        if (retryable && !last) await response.body?.cancel()
        else {
          const text = await response.text()
          throw new Error(`R2 request failed for ${label} (${response.status}): ${text}`)
        }
      } else {
        const lengthHeader = response.headers.get('content-length')
        const parsedLength = lengthHeader ? Number(lengthHeader) : Number.NaN
        const headerLength = Number.isFinite(parsedLength) ? parsedLength : null
        const bodyStartedAt = Date.now()
        let bodyDeadlineMs = r2BodyDeadlineMs(timeoutMs, headerLength)
        const deadlineStepMs = Math.min(1000, Math.max(1, timeoutMs))
        const armDeadline = () => {
          if (deadlineTimer) clearTimeout(deadlineTimer)
          const remainingMs = Math.max(0, bodyDeadlineMs - (Date.now() - bodyStartedAt))
          deadlineTimer = setTimeout(
            () =>
              controller.abort(
                new DOMException(
                  `R2 request for ${label} exceeded ${bodyDeadlineMs}ms (${received} bytes received)`,
                  'TimeoutError',
                ),
              ),
            remainingMs,
          )
        }
        armDeadline()
        const chunks: Buffer[] = []
        reader = response.body?.getReader()
        while (reader) {
          clearTimeout(timer)
          timer = setTimeout(stalled, stallMs)
          const chunk = await reader.read()
          if (chunk.done) break
          received += chunk.value.byteLength
          chunks.push(Buffer.from(chunk.value))
          // bun strips or sends compressed content-length on encoded streams;
          // grow the whole-body budget with received bytes so healthy large
          // transfers finish while throttled sockets still time out.
          const earnedDeadlineMs = r2BodyDeadlineMs(
            timeoutMs,
            Math.max(headerLength ?? 0, received),
          )
          if (
            earnedDeadlineMs >= bodyDeadlineMs + deadlineStepMs ||
            (earnedDeadlineMs > bodyDeadlineMs &&
              earnedDeadlineMs === R2_MAX_BODY_DEADLINE_MS)
          ) {
            bodyDeadlineMs = earnedDeadlineMs
            armDeadline()
          }
        }
        return {
          bytes: Buffer.concat(chunks, received),
          lastModified: response.headers.get('last-modified'),
          contentEncoding: response.headers.get('content-encoding'),
          contentLength: Number.isFinite(parsedLength) ? parsedLength : null,
          acceptRanges: response.headers.get('accept-ranges'),
          etag: response.headers.get('etag')?.replace(/^W\//, '') ?? null,
        }
      }
    } catch (error) {
      if (signal?.aborted) throw signal.reason
      controller.abort(error)
      if (last || !retryable) throw controller.signal.reason
    } finally {
      clearTimeout(timer)
      if (deadlineTimer) clearTimeout(deadlineTimer)
      signal?.removeEventListener('abort', onCallerAbort)
      reader?.releaseLock()
    }
    await waitForR2Retry(r2BackoffMs(attempt), signal)
  }
}

async function requestR2Object(
  method: 'GET' | 'HEAD',
  key: string,
  timeoutMs: number,
  bucket?: string,
  signal?: AbortSignal,
) {
  const config = requireR2Config()
  return requestR2({
    method,
    path: `/${bucket ?? config.bucket}/${encodeKeyPath(key)}`,
    label: key,
    timeoutMs,
    allowNotFound: true,
    signal,
  })
}

export async function downloadFromR2Required(
  key: string,
  timeoutMs?: number,
  bucket?: string,
): Promise<Buffer> {
  const bytes = await readR2Object(key, timeoutMs, bucket)
  if (bytes === null) throw new Error(`R2 download failed for ${key} (404)`)
  return bytes
}

export async function downloadFromR2(key: string): Promise<Buffer | null> {
  const config = getConfig()
  if (!config.endpoint || !config.accessKey || !config.secretKey) return null
  try {
    return await downloadFromR2Required(key)
  } catch {
    return null
  }
}

export type R2Object = {
  key: string
  size: number
  lastModified: string
  etag?: string
}

// single-part uncompressed R2 objects carry the lowercase md5 hex of their bytes
// as ETag; multipart ETags contain '-' and return false so callers fall back to PUT.
export function r2ObjectMatchesBytes(
  existing: R2Object | undefined,
  bytes: Buffer,
): boolean {
  if (!existing || existing.size !== bytes.length || !existing.etag) return false
  if (existing.etag.includes('-')) return false
  return existing.etag === createHash('md5').update(bytes).digest('hex')
}

const R2_HEADS_PER_LIST_PAGE = 15

function isAscii(value: string): boolean {
  for (let i = 0; i < value.length; i++) if (value.charCodeAt(i) > 0x7f) return false
  return true
}

function estimateHexPrefixPages(prefix: string, lastKey: string): number | null {
  if (!lastKey.startsWith(prefix)) return null
  const hex8 = /^([0-9a-f]{8})/.exec(lastKey.slice(prefix.length))?.[1]
  if (!hex8) return null
  return 0x1_0000_0000 / (Number.parseInt(hex8, 16) + 1)
}

type R2ListOptions = { timeoutMs?: number; signal?: AbortSignal; delimiter?: '/' }

async function listR2Page(
  prefix: string,
  continuationToken: string,
  bucket?: string,
  options?: R2ListOptions & { startAfter?: string },
) {
  const config = requireR2Config()
  const path = `/${bucket ?? config.bucket}`
  const params = new URLSearchParams({
    'list-type': '2',
    prefix,
    'max-keys': '1000',
  })
  if (options?.delimiter) params.set('delimiter', options.delimiter)
  if (continuationToken) {
    params.set('continuation-token', continuationToken)
  } else if (options?.startAfter) {
    params.set('start-after', options.startAfter)
  }
  const page = await requestR2({
    method: 'GET',
    path,
    query: params.toString(),
    label: `list ${prefix}`,
    timeoutMs: options?.timeoutMs ?? 25_000,
    signal: options?.signal,
  })
  const xml = page?.bytes.toString('utf8') ?? ''
  const token = xml.match(/<NextContinuationToken>([^<]+)<\/NextContinuationToken>/)
  return { xml, nextToken: token ? decodeXmlText(token[1]) : null }
}

async function listR2ObjectsPage(...args: Parameters<typeof listR2Page>) {
  const { xml, nextToken } = await listR2Page(...args)
  const objects: R2Object[] = []
  for (const match of xml.matchAll(/<Contents>([\s\S]*?)<\/Contents>/g)) {
    const block = match[1]
    const key = block.match(/<Key>([^<]+)<\/Key>/)?.[1]
    const size = Number(block.match(/<Size>(\d+)<\/Size>/)?.[1])
    const lastModified = block.match(/<LastModified>([^<]+)<\/LastModified>/)?.[1]
    const rawEtag = block.match(/<ETag>([^<]+)<\/ETag>/)?.[1]
    const etag = rawEtag
      ? decodeXmlText(rawEtag).replace(/^"|"$/g, '').toLowerCase()
      : undefined
    if (key && Number.isFinite(size) && lastModified) {
      objects.push({
        key: decodeXmlText(key),
        size,
        lastModified: decodeXmlText(lastModified),
        ...(etag ? { etag } : {}),
      })
    }
  }
  return { objects, nextToken }
}

export async function listR2Objects(
  prefix: string,
  bucket?: string,
  options?: R2ListOptions,
): Promise<R2Object[]> {
  const objects: R2Object[] = []
  let continuationToken = ''

  while (true) {
    const page = await listR2ObjectsPage(prefix, continuationToken, bucket, options)
    objects.push(...page.objects)
    if (!page.nextToken) break
    continuationToken = page.nextToken
  }

  return objects
}

// partition a large prefix into disjoint half-open (startAfter, endKey] ranges
// listed concurrently so multi-ten-thousand-key prefixes finish in a few RTTs.
export async function listR2ObjectsPartitioned(
  prefix: string,
  boundaries: readonly string[],
  bucket?: string,
  options?: { timeoutMs?: number; signal?: AbortSignal; concurrency?: number },
): Promise<R2Object[]> {
  const sorted = [...new Set(boundaries)]
    .filter((key) => key.startsWith(prefix) && key > prefix)
    .sort((a, b) => (a < b ? -1 : a > b ? 1 : 0))
  if (sorted.length === 0) return listR2Objects(prefix, bucket, options)

  const ranges: { startAfter?: string; endKey?: string }[] = [
    { endKey: sorted[0] },
    ...sorted
      .slice(0, -1)
      .map((startAfter, i) => ({ startAfter, endKey: sorted[i + 1] })),
    { startAfter: sorted[sorted.length - 1] },
  ]
  const segments: R2Object[][] = Array.from({ length: ranges.length }, () => [])
  const concurrency = Math.max(1, Math.min(options?.concurrency ?? 16, ranges.length))
  let next = 0
  await Promise.all(
    Array.from({ length: concurrency }, async () => {
      while (true) {
        const index = next++
        if (index >= ranges.length) return
        const { startAfter, endKey } = ranges[index]!
        const out = segments[index]!
        let continuationToken = ''
        while (true) {
          const page = await listR2ObjectsPage(prefix, continuationToken, bucket, {
            timeoutMs: options?.timeoutMs,
            signal: options?.signal,
            ...(continuationToken ? {} : { startAfter }),
          })
          let pastEnd = false
          for (const object of page.objects) {
            if (endKey !== undefined && object.key > endKey) {
              pastEnd = true
              break
            }
            out.push(object)
          }
          if (pastEnd || !page.nextToken) break
          continuationToken = page.nextToken
        }
      }
    }),
  )
  return segments.flat()
}

// list `prefix` only while Class A ListObjects ($4.50/M) stays cheaper than
// Class B HeadObject ($0.36/M) for `candidateCount` probes; once a shared
// files/ folder grows past break-even, stop early and HEAD past the frontier.
export async function createExistingR2KeyLookup(
  prefix: string,
  candidateCount: number,
  bucket?: string,
  options?: { timeoutMs?: number; signal?: AbortSignal },
): Promise<(key: string) => Promise<boolean>> {
  const headCheck = async (key: string) =>
    Boolean(await headR2Object(key, options?.timeoutMs, bucket, options?.signal))
  const maxPages = Math.floor(candidateCount / R2_HEADS_PER_LIST_PAGE)
  if (maxPages < 1) return headCheck

  const listed = new Set<string>()
  let continuationToken = ''
  let lastKey = ''
  let pages = 0

  while (true) {
    const page = await listR2ObjectsPage(prefix, continuationToken, bucket, options)
    pages++
    for (const object of page.objects) {
      listed.add(object.key)
      lastKey = object.key
    }
    if (!page.nextToken) {
      return async (key) => (key.startsWith(prefix) ? listed.has(key) : headCheck(key))
    }
    if (pages === 1 && lastKey) {
      const estimatedPages = estimateHexPrefixPages(prefix, lastKey) ?? 0
      if (estimatedPages > maxPages) break
      // split a content-addressed folder once. charge the probe and leave room
      // for one partial page per digit, even when the estimate is optimistic.
      const digits = '0123456789abcdef'
      if (
        prefix.endsWith('/') &&
        estimatedPages >= digits.length &&
        estimatedPages + digits.length <= maxPages
      ) {
        const share = Math.floor(
          (candidateCount - R2_HEADS_PER_LIST_PAGE) / digits.length,
        )
        const lookup = await Promise.all(
          Array.from(digits, (digit) =>
            createExistingR2KeyLookup(prefix + digit, share, bucket, options),
          ),
        )
        return (key) =>
          (lookup[digits.indexOf(key.charAt(prefix.length))] ?? headCheck)(key)
      }
    }
    if (pages >= maxPages) break
    continuationToken = page.nextToken
  }

  const coveredThrough = lastKey
  const asciiFrontier =
    Boolean(coveredThrough) && isAscii(prefix) && isAscii(coveredThrough)
  return async (key) => {
    if (
      asciiFrontier &&
      key.startsWith(prefix) &&
      isAscii(key) &&
      key <= coveredThrough
    ) {
      return listed.has(key)
    }
    return headCheck(key)
  }
}

export async function listR2(prefix: string): Promise<string[]> {
  return (await listR2Objects(prefix)).map((object) => object.key)
}

export async function listR2Prefixes(
  prefix: string,
  bucket?: string,
  options?: { timeoutMs?: number; signal?: AbortSignal },
): Promise<string[]> {
  const prefixes: string[] = []
  let continuationToken = ''

  while (true) {
    const { xml, nextToken } = await listR2Page(prefix, continuationToken, bucket, {
      ...options,
      delimiter: '/',
    })
    for (const match of xml.matchAll(/<CommonPrefixes>([\s\S]*?)<\/CommonPrefixes>/g)) {
      const found = match[1]?.match(/<Prefix>([^<]+)<\/Prefix>/)?.[1]
      if (found) prefixes.push(decodeXmlText(found))
    }

    if (!nextToken) break
    continuationToken = nextToken
  }

  return prefixes
}

export async function deleteFromR2(key: string, bucket?: string): Promise<void> {
  const config = requireR2Config(bucket)
  const path = `/${bucket ?? config.bucket}/${encodeKeyPath(key)}`
  const headers = signR2Request('DELETE', path, '', '')
  const response = await fetch(`${config.endpoint}${path}`, {
    method: 'DELETE',
    headers,
  })
  if (!response.ok && response.status !== 404) {
    const text = await response.text()
    throw new Error(`R2 delete failed for ${key} (${response.status}): ${text}`)
  }
}

function encodeXmlText(value: string): string {
  return value
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;')
    .replace(/'/g, '&apos;')
}

/** deletes up to 1,000 keys per S3 DeleteObjects request. */
export async function deleteR2ObjectsBatch(
  keys: readonly string[],
  bucket?: string,
): Promise<number> {
  if (keys.length === 0) return 0
  const config = requireR2Config()
  const path = `/${bucket ?? config.bucket}`
  const query = 'delete='
  let deleted = 0
  for (let start = 0; start < keys.length; start += 1000) {
    const chunk = keys.slice(start, start + 1000)
    const xml =
      '<?xml version="1.0" encoding="UTF-8"?>' +
      '<Delete><Quiet>true</Quiet>' +
      chunk.map((key) => `<Object><Key>${encodeXmlText(key)}</Key></Object>`).join('') +
      '</Delete>'
    const body = Buffer.from(xml, 'utf8')
    const md5 = createHash('md5').update(body).digest('base64')
    const headers = signR2Request('POST', path, query, body, {
      'content-md5': md5,
      'content-type': 'application/xml',
    })
    const response = await fetch(`${config.endpoint}${path}?${query}`, {
      method: 'POST',
      headers,
      body: xml,
    })
    if (!response.ok) {
      const text = await response.text()
      throw new Error(`R2 batch delete failed (${response.status}): ${text}`)
    }
    const resultXml = await response.text()
    if (/<Error>/.test(resultXml)) {
      throw new Error(`R2 batch delete returned errors: ${resultXml.slice(0, 500)}`)
    }
    deleted += chunk.length
  }
  return deleted
}
