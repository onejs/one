import{copyFile as v,cp as m,mkdir as l,mkdtemp as g,rename as d,rm as w,writeFile as i}from"node:fs/promises";import{dirname as y,join as e,relative as b}from"./hostPaths.js";var H=String.raw`import { createServer } from 'node:http'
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
`;async function q(r,s=!1){await i(e(r,"serve.mjs"),H),s&&await i(e(r,"serve.json"),`{"skipEnv":true}
`)}async function E(r){let s=e(r.root,".vercel"),o=e(s,"output");await l(s,{recursive:!0});let c=await g(e(s,"one-build-")),n=e(c,"next"),u=e(c,"previous"),p=!1,h=!1;try{let a=e(n,"functions","__one","server.func");await l(a,{recursive:!0}),await m(r.assets,e(n,"static"),{recursive:!0,filter:t=>!r.loaderPaths.has(t)}),await m(r.server,e(a,"server"),{recursive:!0});for(let t of r.staticPaths){let f=e(a,"assets",b(r.assets,t));await l(y(f),{recursive:!0}),await v(t,f)}await i(e(a,".vc-config.json"),JSON.stringify({runtime:"nodejs22.x",handler:"server/serve.mjs",launcherType:"Nodejs"})),await i(e(n,"config.json"),JSON.stringify({version:3,routes:[{src:"/version\\.json",headers:{"cache-control":"no-cache"},continue:!0},{handle:"filesystem"},{src:"/.*",dest:"/__one/server"}]}));try{await d(o,u),h=!0}catch(t){if(!(t instanceof Error&&"code"in t&&t.code==="ENOENT"))throw t}await d(n,o),p=!0}finally{!p&&h&&await d(u,o),await w(c,{recursive:!0,force:!0})}return o}export{q as writeNodeListener,E as writeVercelOutput};
