import site from '../server/server.mjs'

const releasePath = /^\/(?:one-cli\/(?:channels\/preview|3\.0\.0-preview\.[a-z0-9.-]+\/one-(?:darwin-arm64|linux-(?:x64|arm64))(?:\.sha256)?)|one-native\/(?:pins\/[a-f0-9]{40}\.json|archives\/[a-f0-9]{64}\.tgz))$/

export default {
  async fetch(request, env, context) {
    const path = new URL(request.url).pathname
    if (!releasePath.test(path)) return site.fetch(request, env, context)
    const head = request.method === 'HEAD'
    if (!head && request.method !== 'GET') {
      return new Response(null, { status: 405, headers: { Allow: 'GET, HEAD' } })
    }

    const key = 'one-preview' + path
    let object
    try {
      object = head
        ? await env.RELEASES.head(key)
        : await env.RELEASES.get(key, { range: request.headers })
    } catch (error) {
      if (!(error instanceof Error) || !error.message.endsWith('(10039)')) throw error
      const info = await env.RELEASES.head(key)
      if (!info) return new Response(null, { status: 404 })
      return new Response(null, {
        status: 416,
        headers: { 'Content-Range': 'bytes */' + info.size },
      })
    }
    if (!object) return new Response(null, { status: 404 })

    const headers = new Headers({ 'Accept-Ranges': 'bytes', ETag: object.httpEtag })
    object.writeHttpMetadata(headers)
    const { offset, length } = object.range ?? {}
    if (typeof offset === 'number' && length > 0 && length < object.size) {
      headers.set('Content-Range', 'bytes ' + offset + '-' + (offset + length - 1) + '/' + object.size)
      headers.set('Content-Length', String(length))
      return new Response(object.body, { status: 206, headers })
    }
    headers.set('Content-Length', String(object.size))
    return new Response(head ? null : object.body, { headers })
  },
}
