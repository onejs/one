import { createReadStream } from 'node:fs'
import { realpath, stat } from 'node:fs/promises'
import { extname, isAbsolute, relative, resolve, sep } from 'node:path'
import { Readable } from 'node:stream'
import { fileURLToPath } from 'node:url'
import { hashedAssetDirectory } from './hashedAssets'
import type { ReadableStreamDefaultReader } from 'node:stream/web'

export function selectEncoding(header: string | null) {
  const weights = new Map<string, number>()
  for (const item of header?.toLowerCase().split(',') ?? []) {
    const [name, parameter] = item.trim().split(/\s*;\s*/, 2)
    const weight =
      parameter === undefined ? 1 : Number(parameter.replace(/^q\s*=\s*/, ''))
    if (weight >= 0 && weight <= 1) weights.set(name, weight)
  }
  const wildcard = weights.get('*') ?? 0
  const br = weights.get('br') ?? wildcard
  const gzip = weights.get('gzip') ?? wildcard
  if ((weights.get('identity') ?? 0) > Math.max(br, gzip)) return
  if (br > 0 && br >= gzip) return 'br'
  if (gzip > 0) return 'gzip'
}

type ByteRange =
  | { status: 206; start: number; end: number; headers: Record<string, string> }
  | { status: 416; headers: Record<string, string> }

export function selectByteRange(
  header: string | null,
  size: number,
): ByteRange | undefined {
  const match = header && /^bytes=(\d*)-(\d*)$/.exec(header.trim())
  if (!match || (!match[1] && !match[2])) return
  const start = match[1] ? Number(match[1]) : Math.max(0, size - Number(match[2]))
  const end = match[1] && match[2] ? Math.min(Number(match[2]), size - 1) : size - 1
  if (start > end)
    return {
      status: 416,
      headers: { 'content-length': '0', 'content-range': `bytes */${size}` },
    }
  return {
    status: 206,
    start,
    end,
    headers: {
      'accept-ranges': 'bytes',
      'content-length': String(end - start + 1),
      'content-range': `bytes ${start}-${end}/${size}`,
    },
  }
}

function missingFile(error: NodeJS.ErrnoException) {
  if (error.code === 'ENOENT' || error.code === 'ENOTDIR') return null
  throw error
}

function contains(root: string, file: string) {
  const offset = relative(root, file)
  return offset !== '..' && !offset.startsWith(`..${sep}`) && !isAbsolute(offset)
}

interface ServedFile {
  file: string
  size: number
  modified: string
}

export function decodeAssetPath(pathname: string) {
  try {
    const path = decodeURIComponent(pathname)
    if (!path.includes('\0')) return path
  } catch {
    return
  }
}

export async function resolveContainedFile(
  base: string,
  target: string,
): Promise<ServedFile | null> {
  if (!contains(base, target)) return null
  const file = await realpath(target).catch(missingFile)
  if (!file || !contains(base, file)) return null
  const info = await stat(file).catch(missingFile)
  if (!info?.isFile()) return null
  return { file, size: info.size, modified: info.mtime.toUTCString() }
}

function responseStream(file: string, range?: { start: number; end: number }) {
  let reader: ReadableStreamDefaultReader<Uint8Array> | undefined
  return new ReadableStream<Uint8Array>(
    {
      async pull(controller) {
        reader ??= Readable.toWeb(createReadStream(file, range)).getReader()
        const result = await reader.read()
        if (result.done) controller.close()
        else controller.enqueue(result.value)
      },
      cancel(reason) {
        return reader?.cancel(reason)
      },
    },
    // the default stream queue pulls before the server can flush headers
    { highWaterMark: 0 },
  )
}

export function createFileAssets(
  directory: URL,
  compressedPaths: ReadonlySet<string>,
  types: Readonly<Record<string, string>>,
) {
  let root: Promise<string | null> | undefined
  // build output does not move, so each served file resolves once and its
  // headers need no disk round trip
  const served = new Map<string, ServedFile>()
  return {
    async fetch(request: Request, generatedPath?: string) {
      const missing = () => new Response(null, { status: 404 })
      if (request.method !== 'GET' && request.method !== 'HEAD') return missing()
      const path = generatedPath ?? decodeAssetPath(new URL(request.url).pathname)
      if (!path || path.endsWith('/') || path.includes('\0')) return missing()
      const base = await (root ??= realpath(fileURLToPath(directory)).catch(missingFile))
      if (!base) return missing()
      const candidate = resolve(base, `.${path}`)
      if (!contains(base, candidate)) return missing()
      const canonicalPath = '/' + relative(base, candidate).split(sep).join('/')
      const variant = compressedPaths.has(canonicalPath)
      const range = generatedPath === undefined ? request.headers.get('range') : null
      const compressed =
        variant &&
        !range &&
        selectEncoding(request.headers.get('accept-encoding')) === 'br'
      const target = compressed ? candidate + '.br' : candidate
      const entry = served.get(target) ?? (await resolveContainedFile(base, target))
      if (!entry) return missing()
      served.set(target, entry)
      const immutable = canonicalPath.startsWith(`/${hashedAssetDirectory}/`)
      // a hashed file never changes, so it carries no date to revalidate against
      const headers = {
        'content-length': String(entry.size),
        'content-type':
          types[extname(candidate).toLowerCase()] ?? 'application/octet-stream',
        ...(!immutable && { 'last-modified': entry.modified }),
        ...(variant && { vary: 'Accept-Encoding' }),
        ...(compressed && { 'content-encoding': 'br' }),
        ...(immutable && {
          'cache-control': 'public, max-age=31536000, immutable',
        }),
        ...(canonicalPath === '/version.json' && { 'cache-control': 'no-cache' }),
      }
      if (request.method === 'HEAD') return new Response(null, { headers })
      const ifRange = request.headers.get('if-range')
      const selected = selectByteRange(
        !ifRange || ifRange === headers['last-modified'] ? range : null,
        entry.size,
      )
      if (selected?.status === 416)
        return new Response(null, {
          status: selected.status,
          headers: { ...headers, ...selected.headers },
        })
      const body = responseStream(
        entry.file,
        selected && { start: selected.start, end: selected.end },
      )
      return new Response(body, {
        status: selected?.status,
        headers: selected ? { ...headers, ...selected.headers } : headers,
      })
    },
  }
}
