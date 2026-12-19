import { existsSync } from 'node:fs'
import { readdir, readFile, realpath } from 'node:fs/promises'
import { join, relative, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { resolveContainedFile } from '@one/bundler/file-assets'
import { frameworkFile } from '@one/bundler/framework-files'
import { posixSeparators } from '@one/host-paths'
import { jsonObject } from './json'

type JsonRpcId = string | number | null
type JsonRpcRequest = {
  jsonrpc: '2.0'
  id?: JsonRpcId
  method: string
  params?: Record<string, unknown>
}
type DocEntry = {
  slug: string
  title: string
  summary: string
  content: string
}

const PROTOCOL_VERSION = '2024-11-05'
const SERVER_INFO = { name: 'one-mcp', version: '3.0.0' }
const CONTENT_LENGTH = Buffer.from('Content-Length:')
const MAX_REQUEST_BYTES = 1024 * 1024
const MAX_HEADER_BYTES = 8192

function resolveDocsDir(root: string, releaseRoot?: URL): string | null {
  const candidates = [
    releaseRoot ? fileURLToPath(new URL('docs', releaseRoot)) : null,
    join(root, '.one/docs'),
    join(root, 'node_modules/one/docs'),
    frameworkFile('packages/one-v3/docs'),
  ]
  for (const dir of candidates) {
    if (dir && existsSync(dir)) return dir
  }
  return null
}

export function summarizeDoc(
  markdown: string,
  slug: string,
): { title: string; summary: string } {
  const front = /^---\r?\n([\s\S]*?)\r?\n---\r?\n/.exec(markdown)
  const field = (key: string) =>
    front?.[1]
      .split(/\r?\n/)
      .find((line) => line.startsWith(`${key}:`))
      ?.slice(key.length + 1)
      .trim()
      .replace(/^"(.*)"$/, '$1')
  const lines = markdown
    .slice(front?.[0].length ?? 0)
    .split(/\r?\n/)
    .map((line) => line.trim())
  const heading = lines.find((line) => line.startsWith('# '))
  const title = field('title') ?? (heading ? heading.slice(2).trim() : slug)
  const paragraph = lines.find(
    (line) =>
      line.length > 0 &&
      !line.startsWith('#') &&
      !line.startsWith('|') &&
      !line.startsWith('```') &&
      !line.startsWith('- ') &&
      !line.startsWith('<'),
  )
  return { title, summary: (field('description') ?? paragraph ?? '').slice(0, 200) }
}

// a doc's slug names its folders with `/` on every host
export async function listDocs(docsDir: string | null): Promise<DocEntry[]> {
  if (!docsDir) return []
  const base = await realpath(docsDir)
  const files = (await readdir(base, { recursive: true, withFileTypes: true }))
    .filter(
      (entry) => entry.name.endsWith('.md') && (entry.isFile() || entry.isSymbolicLink()),
    )
    .map((entry) => posixSeparators(relative(base, join(entry.parentPath, entry.name))))
    .sort((a, b) => (a === 'README.md' ? -1 : b === 'README.md' ? 1 : a.localeCompare(b)))
  const entries: DocEntry[] = []
  for (const file of files) {
    const slug = file.replace(/\.md$/, '')
    const entry = await resolveContainedFile(base, join(base, file))
    if (!entry) continue
    const content = await readFile(entry.file, 'utf8')
    const { title, summary } = summarizeDoc(content, slug)
    entries.push({ slug, title, summary, content })
  }
  return entries
}

async function searchDocs(docsDir: string | null, query: string, limit = 8) {
  const terms = query
    .toLowerCase()
    .split(/\s+/)
    .filter((term) => term.length > 0)
  if (!terms.length) return []
  const docs = await listDocs(docsDir)
  const hits: { slug: string; title: string; score: number; snippet: string }[] = []
  for (const doc of docs) {
    const sections = doc.content.split(/(?=^##\s+)/m)
    for (const section of sections) {
      const lower = section.toLowerCase()
      let score = 0
      for (const term of terms) {
        let index = lower.indexOf(term)
        while (index !== -1) {
          score += 1
          index = lower.indexOf(term, index + term.length)
        }
        if (
          doc.slug.toLowerCase().includes(term) ||
          doc.title.toLowerCase().includes(term)
        )
          score += 3
      }
      if (score > 0) {
        hits.push({
          slug: doc.slug,
          title: doc.title,
          score,
          snippet: section.trim().slice(0, 800),
        })
      }
    }
  }
  hits.sort((a, b) => b.score - a.score)
  return hits.slice(0, Math.max(1, Math.min(limit, 20)))
}

function asRecord(value: unknown): Record<string, unknown> {
  if (typeof value !== 'object' || value === null || Array.isArray(value)) return {}
  return Object.fromEntries(Object.entries(value))
}

function asString(value: unknown): string | undefined {
  return typeof value === 'string' && value.length > 0 ? value : undefined
}

function asBoolean(value: unknown): boolean | undefined {
  return typeof value === 'boolean' ? value : undefined
}

function asStringArray(value: unknown): string[] | undefined {
  if (!Array.isArray(value)) return undefined
  return value.filter((item): item is string => typeof item === 'string')
}

const TOOLS = [
  {
    name: 'one_docs_list',
    description: 'List all bundled One documentation pages with titles and summaries.',
    inputSchema: { type: 'object', properties: {}, additionalProperties: false },
  },
  {
    name: 'one_docs_read',
    description:
      'Read a bundled One documentation guide by slug (for example README, app-model, routing, styling, typescript, graphics, native, stage-and-skins, testing, upgrade).',
    inputSchema: {
      type: 'object',
      properties: { slug: { type: 'string', description: 'Document slug without .md' } },
      required: ['slug'],
      additionalProperties: false,
    },
  },
  {
    name: 'one_docs_search',
    description:
      'Search bundled One docs by API name or keyword (for example VirtualList, Presence, Purchases, Shader, one verify).',
    inputSchema: {
      type: 'object',
      properties: {
        query: { type: 'string', description: 'Search query' },
        limit: { type: 'number', description: 'Maximum matching sections to return' },
      },
      required: ['query'],
      additionalProperties: false,
    },
  },
  {
    name: 'one_check',
    description:
      'Run one check on the One project and return structured portable JSX, CSS, import, and TypeScript diagnostics.',
    inputSchema: {
      type: 'object',
      properties: {
        root: {
          type: 'string',
          description: 'Project root directory (defaults to server root)',
        },
        target: {
          type: 'string',
          description:
            'Optional target: all, shared, web, native, ios, android, macos, or linux',
        },
        types: { type: 'boolean', description: 'Run TypeScript checks (default true)' },
        fix: {
          type: 'boolean',
          description: 'Apply safe JSX attribute fixes (default false)',
        },
      },
      additionalProperties: false,
    },
  },
  {
    name: 'one_verify',
    description:
      'Build the One web app, run authored *.one.test.ts suites, and audit every static page and one sample per dynamic route at 390px and 1024px in light and dark for accessibility, overflow, 200% text overflow, and scroll performance.',
    inputSchema: {
      type: 'object',
      properties: {
        root: {
          type: 'string',
          description: 'Project root directory (defaults to server root)',
        },
        paths: {
          type: 'array',
          items: { type: 'string' },
          description: 'Optional test file paths to run',
        },
        fps: { type: 'boolean', description: 'Also sample FPS during authored tests' },
      },
      additionalProperties: false,
    },
  },
  {
    name: 'one_capture',
    description:
      'Capture a route of the One app as a PNG and return the image. The web target builds and serves the app in headless Chrome, or uses url when a server is running. The ios target opens the route in an installed app on a simulator and can also record an MP4 for duration seconds.',
    inputSchema: {
      type: 'object',
      properties: {
        root: { type: 'string', description: 'Optional project root directory' },
        path: { type: 'string', description: 'Route path (default /)' },
        target: { type: 'string', description: 'web (default) or ios' },
        url: { type: 'string', description: 'Running web server to capture (web)' },
        device: { type: 'string', description: 'Simulator UDID (ios)' },
        app: { type: 'string', description: 'Built .app to install (ios)' },
        bundleId: { type: 'string', description: 'Installed bundle ID (ios)' },
        scheme: {
          type: 'string',
          description: 'App URL scheme, for paths other than / (ios)',
        },
        duration: {
          type: 'number',
          description: 'Also record an MP4 for this many seconds (ios)',
        },
      },
      additionalProperties: false,
    },
  },
  {
    name: 'one_feedback_list',
    description:
      'List feedback people sent from the running app with the dev menu: their message, route, and the marked elements with text and component names. Open reports only unless all is true.',
    inputSchema: {
      type: 'object',
      properties: { all: { type: 'boolean', description: 'Include resolved reports' } },
      additionalProperties: false,
    },
  },
  {
    name: 'one_feedback_get',
    description:
      'Read one feedback report with its marked screenshot as an image, the elements under the marks, the route, recent errors, and device and build details.',
    inputSchema: {
      type: 'object',
      properties: { id: { type: 'string', description: 'Feedback id' } },
      required: ['id'],
      additionalProperties: false,
    },
  },
  {
    name: 'one_feedback_resolve',
    description: 'Mark a feedback report resolved with a short note on what changed.',
    inputSchema: {
      type: 'object',
      properties: {
        id: { type: 'string', description: 'Feedback id' },
        note: { type: 'string', description: 'What changed' },
      },
      required: ['id', 'note'],
      additionalProperties: false,
    },
  },
] as const

export async function handleMcpRequest(
  request: JsonRpcRequest,
  context: { root: string; releaseRoot?: URL },
): Promise<object | null> {
  const { id, method, params = {} } = request
  const reply = (result: unknown) =>
    id === undefined ? null : { jsonrpc: '2.0', id, result }
  const fail = (code: number, message: string) =>
    id === undefined ? null : { jsonrpc: '2.0', id, error: { code, message } }

  try {
    if (method === 'initialize') {
      return reply({
        protocolVersion: PROTOCOL_VERSION,
        capabilities: { tools: {}, resources: {} },
        serverInfo: SERVER_INFO,
      })
    }
    if (method === 'notifications/initialized' || method === 'notifications/cancelled') {
      return null
    }
    if (method === 'ping') return reply({})

    const docsDir = resolveDocsDir(context.root, context.releaseRoot)

    if (method === 'resources/list') {
      const docs = await listDocs(docsDir)
      return reply({
        resources: docs.map((doc) => ({
          uri: `one://docs/${doc.slug}`,
          name: doc.title,
          description: doc.summary,
          mimeType: 'text/markdown',
        })),
      })
    }

    if (method === 'resources/read') {
      const uri = asString(params.uri)
      if (!uri || !uri.startsWith('one://docs/'))
        return fail(-32602, 'Expected a one://docs/<slug> resource URI')
      const slug = uri.slice('one://docs/'.length).replace(/\.md$/, '')
      const docs = await listDocs(docsDir)
      const doc = docs.find((entry) => entry.slug === slug)
      if (!doc) return fail(-32602, `Unknown One doc resource: ${slug}`)
      return reply({ contents: [{ uri, mimeType: 'text/markdown', text: doc.content }] })
    }

    if (method === 'tools/list') {
      return reply({ tools: TOOLS })
    }

    if (method === 'tools/call') {
      const name = asString(params.name)
      const args = asRecord(params.arguments)
      const textResult = (text: string, isError = false) =>
        reply({
          content: [{ type: 'text', text }],
          ...(isError ? { isError: true } : {}),
        })

      if (name === 'one_docs_list') {
        const docs = await listDocs(docsDir)
        return textResult(
          JSON.stringify(
            docs.map(({ slug, title, summary }) => ({ slug, title, summary })),
            null,
            2,
          ),
        )
      }
      if (name === 'one_docs_read') {
        const rawSlug = asString(args.slug)
        if (!rawSlug) return textResult('Missing required parameter: slug', true)
        const slug = rawSlug.replace(/\.md$/, '')
        const docs = await listDocs(docsDir)
        const doc = docs.find((entry) => entry.slug === slug)
        if (!doc) {
          return textResult(
            `Unknown doc "${slug}". Available: ${docs.map((entry) => entry.slug).join(', ')}`,
            true,
          )
        }
        return textResult(doc.content)
      }
      if (name === 'one_docs_search') {
        const query = asString(args.query)
        if (!query) return textResult('Missing required parameter: query', true)
        const limit = typeof args.limit === 'number' ? args.limit : 8
        const hits = await searchDocs(docsDir, query, limit)
        return textResult(JSON.stringify(hits, null, 2))
      }
      if (name === 'one_check') {
        const { checkProject } = await import('../../one-v3/src/check')
        const result = await checkProject({
          root: resolve(asString(args.root) ?? context.root),
          target: asString(args.target),
          types: asBoolean(args.types),
          fix: asBoolean(args.fix),
        })
        return textResult(JSON.stringify(result, null, 2), result.errors > 0)
      }
      if (name === 'one_verify') {
        const { verifyProject } = await import('./testCommands')
        const report = await verifyProject({
          root: resolve(asString(args.root) ?? context.root),
          paths: asStringArray(args.paths) ?? [],
          fps: asBoolean(args.fps),
        })
        const summary = {
          passed: report.passed,
          build: report.build,
          tests: report.tests,
          failures: report.failures,
          audits: report.audits.map((audit) => ({
            path: audit.path,
            appearance: audit.appearance,
            width: audit.width,
            passed: audit.passed,
            accessibleNodeCount: audit.accessibility.length,
            accessibilitySample: audit.accessibility.slice(0, 60),
            unnamedControls: audit.unnamedControls,
            overflow: audit.overflow,
            dynamicTypeOverflow: audit.dynamicTypeOverflow,
            pageErrors: audit.pageErrors,
            scroll: audit.scroll,
          })),
        }
        return textResult(JSON.stringify(summary, null, 2), !report.passed)
      }
      if (name === 'one_capture') {
        const { captureRoute } = await import('./capture')
        const duration = args.duration
        if (duration !== undefined && typeof duration !== 'number') {
          throw new Error('duration must be a number')
        }
        const capture = await captureRoute({
          root: resolve(asString(args.root) ?? context.root),
          path: typeof args.path === 'string' ? args.path : undefined,
          target: asString(args.target),
          url: asString(args.url),
          device: asString(args.device),
          app: asString(args.app),
          bundleId: asString(args.bundleId),
          scheme: asString(args.scheme),
          duration: duration !== undefined ? String(duration) : undefined,
        })
        return reply({
          content: [
            { type: 'text', text: JSON.stringify(capture, null, 2) },
            {
              type: 'image',
              mimeType: 'image/png',
              data: (await readFile(capture.screenshot)).toString('base64'),
            },
          ],
        })
      }
      if (name === 'one_feedback_list') {
        const { describeFeedback, listFeedback } = await import('./feedbackInbox')
        const entries = (await listFeedback(context.root)).filter(
          (entry) => asBoolean(args.all) || !entry.resolved,
        )
        return textResult(
          entries.length
            ? entries.map(describeFeedback).join('\n\n')
            : 'No open feedback.',
        )
      }
      if (name === 'one_feedback_get') {
        const feedbackId = asString(args.id)
        if (!feedbackId) return textResult('Missing required parameter: id', true)
        const { getFeedback } = await import('./feedbackInbox')
        const entry = await getFeedback(context.root, feedbackId)
        return reply({
          content: [
            { type: 'text', text: JSON.stringify(entry, null, 2) },
            ...(entry.screenshot
              ? [
                  {
                    type: 'image',
                    mimeType: 'image/png',
                    data: (await readFile(entry.screenshot)).toString('base64'),
                  },
                ]
              : []),
          ],
        })
      }
      if (name === 'one_feedback_resolve') {
        const feedbackId = asString(args.id)
        const note = asString(args.note)
        if (!feedbackId || note === undefined)
          return textResult('Missing required parameters: id and note', true)
        const { resolveFeedback } = await import('./feedbackInbox')
        await resolveFeedback(context.root, feedbackId, note)
        return textResult(`Resolved ${feedbackId}`)
      }
      return fail(-32601, `Unknown tool: ${name ?? ''}`)
    }

    return fail(-32601, `Method not found: ${method}`)
  } catch (error) {
    return fail(-32603, error instanceof Error ? error.message : String(error))
  }
}

export async function runMcpServer(options: { root: string; releaseRoot?: URL }) {
  // stdout is reserved strictly for JSON-RPC frames; redirect incidental logs to stderr
  const originalLog = console.log
  console.log = (...args: unknown[]) => console.error(...args)
  let buffer: Buffer = Buffer.alloc(0)
  let useContentLength = false

  const send = (payload: object) => {
    const json = JSON.stringify(payload)
    if (useContentLength) {
      const bytes = Buffer.byteLength(json, 'utf8')
      process.stdout.write(`Content-Length: ${bytes}\r\n\r\n${json}`)
    } else {
      process.stdout.write(json + '\n')
    }
  }

  const processMessage = async (raw: string) => {
    const trimmed = raw.trim()
    if (!trimmed) return
    let parsed: unknown
    try {
      parsed = JSON.parse(trimmed)
    } catch {
      send({ jsonrpc: '2.0', id: null, error: { code: -32700, message: 'Parse error' } })
      return
    }
    if (
      !jsonObject(parsed) ||
      parsed.jsonrpc !== '2.0' ||
      typeof parsed.method !== 'string' ||
      (parsed.id !== undefined &&
        parsed.id !== null &&
        typeof parsed.id !== 'string' &&
        (typeof parsed.id !== 'number' || !Number.isFinite(parsed.id))) ||
      (parsed.params !== undefined && !jsonObject(parsed.params))
    ) {
      send({
        jsonrpc: '2.0',
        id: null,
        error: { code: -32600, message: 'Invalid Request' },
      })
      return
    }
    const response = await handleMcpRequest(
      { jsonrpc: '2.0', id: parsed.id, method: parsed.method, params: parsed.params },
      options,
    )
    if (response) send(response)
  }

  try {
    for await (const chunk of process.stdin) {
      buffer = Buffer.concat([
        buffer,
        Buffer.isBuffer(chunk) ? chunk : Buffer.from(chunk),
      ])
      while (buffer.length > 0) {
        if (buffer.subarray(0, CONTENT_LENGTH.length).equals(CONTENT_LENGTH)) {
          useContentLength = true
          const headerEnd = buffer.indexOf('\r\n\r\n')
          if (
            headerEnd > MAX_HEADER_BYTES ||
            (headerEnd === -1 && buffer.length > MAX_HEADER_BYTES)
          )
            throw new Error('MCP headers are too large')
          if (headerEnd === -1) break
          const header = buffer.toString('ascii', 0, headerEnd)
          const match = /^Content-Length:[ \t]*(\d+)[ \t]*(?:\r\n|$)/.exec(header)
          const length = match ? Number(match[1]) : NaN
          if (!Number.isSafeInteger(length) || length > MAX_REQUEST_BYTES)
            throw new Error('Invalid MCP Content-Length')
          const bodyStart = headerEnd + 4
          if (buffer.length < bodyStart + length) break
          await processMessage(buffer.toString('utf8', bodyStart, bodyStart + length))
          buffer = buffer.subarray(bodyStart + length)
        } else {
          const newline = buffer.indexOf('\n')
          if ((newline === -1 ? buffer.length : newline) > MAX_REQUEST_BYTES)
            throw new Error('MCP request is too large')
          if (newline === -1) break
          await processMessage(buffer.toString('utf8', 0, newline))
          buffer = buffer.subarray(newline + 1)
        }
      }
    }
  } finally {
    console.log = originalLog
  }
}
