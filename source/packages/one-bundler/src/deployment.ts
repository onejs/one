import { copyFile, cp, mkdir, mkdtemp, rename, rm, writeFile } from 'node:fs/promises'
import { dirname, join, relative } from './hostPaths'

const nodeListener = String.raw`import { createServer } from 'node:http'
import { Readable } from 'node:stream'
import { pipeline } from 'node:stream/promises'
import { pathToFileURL } from 'node:url'
import { constants, createBrotliCompress, createGzip } from 'node:zlib'
import app, { selectEncoding } from './server.mjs'

export default async function handle(request, response) {
  try {
    const rawHost = typeof request.headers.host === 'string' ? request.headers.host.trim() : ''
    if (rawHost && !/^(?:[a-z0-9.-]+|\[[0-9a-f:]+\])(?::\d{1,5})?$/i.test(rawHost)) {
      response.writeHead(400).end('Bad Request')
      return
    }
    const scheme = request.headers['x-forwarded-proto'] === 'https' ? 'https' : 'http'
    const rawPath = request.url?.startsWith('/') ? request.url : '/'
    let originUrl
    let url
    try {
      originUrl = new URL(scheme + '://' + (rawHost || 'localhost'))
      url = new URL(originUrl.origin + rawPath)
    } catch {
      response.writeHead(400).end('Bad Request')
      return
    }
    if (url.origin !== originUrl.origin) {
      response.writeHead(400).end('Bad Request')
      return
    }
    const headers = new Headers()
    for (const [name, value] of Object.entries(request.headers)) {
      if (Array.isArray(value)) for (const part of value) headers.append(name, part)
      else if (value !== undefined) headers.set(name, value)
    }
    const controller = new AbortController()
    response.once('close', () => {
      if (!response.writableFinished) controller.abort()
    })
    const method = request.method || 'GET'
    const body = method === 'GET' || method === 'HEAD' ? undefined : Readable.toWeb(request)
    const result = await app.fetch(new Request(url, {
      method, headers, body, duplex: 'half', signal: controller.signal,
    }))
    response.statusCode = result.status
    for (const [name, value] of result.headers) {
      if (name !== 'set-cookie') response.setHeader(name, value)
    }
    const cookies = result.headers.getSetCookie()
    if (cookies.length) response.setHeader('set-cookie', cookies)
    const contentType = result.headers.get('content-type')?.split(';', 1)[0]
    const cacheControl = result.headers.get('cache-control') ?? ''
    const compressible =
      result.status === 200 &&
      Number(result.headers.get('content-length')) >= 1024 &&
      ['text/html', 'text/javascript', 'application/javascript', 'text/css'].includes(contentType) &&
      !result.headers.has('content-encoding') &&
      !result.headers.has('etag') &&
      !cookies.length &&
      !/(?:^|,)\s*(?:private|no-store|no-transform)\b/i.test(cacheControl)
    let encoding
    if (compressible) {
      const vary = result.headers.get('vary')
      if (!vary || !/(?:^|,)\s*(?:accept-encoding|\*)\s*(?:,|$)/i.test(vary))
        response.setHeader('vary', vary ? vary + ', Accept-Encoding' : 'Accept-Encoding')
      encoding = selectEncoding(headers.get('accept-encoding'))
      if (encoding) {
        response.setHeader('content-encoding', encoding)
        response.removeHeader('content-length')
      }
    }
    if (!result.body) return response.end()
    response.flushHeaders()
    const stream = Readable.fromWeb(result.body)
    if (!encoding) return await pipeline(stream, response)
    const compressor = encoding === 'br'
      ? createBrotliCompress({ params: { [constants.BROTLI_PARAM_QUALITY]: 5 } })
      : createGzip()
    await pipeline(stream, compressor, response)
  } catch (error) {
    if (response.destroyed) return
    if (response.headersSent) response.destroy(error)
    else {
      response.removeHeader('content-encoding')
      response.removeHeader('content-length')
      response.writeHead(500).end('Internal Server Error')
    }
  }
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const host = process.env.HOST ?? '0.0.0.0'
  const port = Number(process.env.PORT ?? process.env.ONE_PORT ?? 3000)
  createServer(handle).listen(port, host)
}
`

export async function writeNodeListener(server: string, skipEnv = false) {
  await writeFile(join(server, 'serve.mjs'), nodeListener)
  if (skipEnv) await writeFile(join(server, 'serve.json'), '{"skipEnv":true}\n')
}

export async function writeVercelOutput(options: {
  root: string
  assets: string
  server: string
  staticPaths: ReadonlySet<string>
  loaderPaths: ReadonlySet<string>
}) {
  const root = join(options.root, '.vercel')
  const output = join(root, 'output')
  await mkdir(root, { recursive: true })
  const scratch = await mkdtemp(join(root, 'one-build-'))
  const next = join(scratch, 'next')
  const previous = join(scratch, 'previous')
  let published = false
  let restore = false
  try {
    const fn = join(next, 'functions', '__one', 'server.func')
    await mkdir(fn, { recursive: true })
    await cp(options.assets, join(next, 'static'), {
      recursive: true,
      filter: (path) => !options.loaderPaths.has(path),
    })
    await cp(options.server, join(fn, 'server'), { recursive: true })
    for (const path of options.staticPaths) {
      const destination = join(fn, 'assets', relative(options.assets, path))
      await mkdir(dirname(destination), { recursive: true })
      await copyFile(path, destination)
    }
    await writeFile(
      join(fn, '.vc-config.json'),
      JSON.stringify({
        runtime: 'nodejs22.x',
        handler: 'server/serve.mjs',
        launcherType: 'Nodejs',
      }),
    )
    await writeFile(
      join(next, 'config.json'),
      JSON.stringify({
        version: 3,
        routes: [
          {
            src: '/version\\.json',
            headers: { 'cache-control': 'no-cache' },
            continue: true,
          },
          { handle: 'filesystem' },
          { src: '/.*', dest: '/__one/server' },
        ],
      }),
    )
    try {
      await rename(output, previous)
      restore = true
    } catch (error) {
      if (!(error instanceof Error && 'code' in error && error.code === 'ENOENT'))
        throw error
    }
    await rename(next, output)
    published = true
  } finally {
    if (!published && restore) await rename(previous, output)
    await rm(scratch, { recursive: true, force: true })
  }
  return output
}
