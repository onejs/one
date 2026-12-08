import { createMiddleware } from 'one'
import { renderDocMarkdown, renderSkillMarkdown } from '~/features/docs/rawMarkdown'
import { installScriptResponse } from '~/features/install/installScript'

// `curl -fsSL https://onestack.dev | sh` installs, while browsers get the homepage
const CLI_USER_AGENT = /^(?:curl|wget|fetch|httpie|libcurl|xh|aria2)\b/i

const MARKDOWN_HEADERS = {
  'Content-Type': 'text/markdown; charset=utf-8',
  'Cache-Control': 'public, max-age=300',
}

export default createMiddleware(async ({ request, next }) => {
  if (request.method !== 'GET' && request.method !== 'HEAD') return next()
  const url = new URL(request.url)
  const path = url.pathname

  if (path === '/') {
    if (
      CLI_USER_AGENT.test(request.headers.get('user-agent') ?? '') &&
      !request.headers.get('accept')?.includes('text/html')
    )
      return installScriptResponse(request)
    const response = await next()
    if (!response) return response
    const headers = new Headers(response.headers)
    headers.append('Vary', 'User-Agent, Accept')
    return new Response(response.body, { status: response.status, headers })
  }

  if (path === '/skill.md' || path === '/SKILL.md') {
    return new Response(renderSkillMarkdown(url.origin), { headers: MARKDOWN_HEADERS })
  }

  if (path === '/native.md') {
    const md = renderDocMarkdown('native', 'overview', url.origin)
    if (md) return new Response(md, { headers: MARKDOWN_HEADERS })
  }

  const docMatch = /^\/(docs|native)\/([a-z0-9-]+)\.md$/i.exec(path)
  if (docMatch) {
    const section = docMatch[1] === 'native' ? 'native' : 'docs'
    const slug = docMatch[2]!
    const md = renderDocMarkdown(section, slug, url.origin)
    if (md) return new Response(md, { headers: MARKDOWN_HEADERS })
    return new Response(`Document not found: ${path}\n`, {
      status: 404,
      headers: { 'Content-Type': 'text/plain; charset=utf-8' },
    })
  }

  return next()
})
