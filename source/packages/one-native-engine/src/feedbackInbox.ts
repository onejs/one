import { existsSync } from 'node:fs'
import { mkdir, readdir, readFile, rename, writeFile } from 'node:fs/promises'
import { join } from 'node:path'
import { jsonArray, jsonObject, jsonString, parseJsonObject } from './json'
import { isSameOriginDevRequest } from './nativeDevRequest'
import type { DevFeedbackReport } from '../../one-v3/src/devMenu/types'

export const FEEDBACK_PATH = '/__one/feedback'
const MAX_BODY_BYTES = 16 * 1024 * 1024
const ID = /^[a-z0-9-]{1,64}$/

export type FeedbackEntry = {
  report: DevFeedbackReport
  folder: string
  screenshot: string | null
  resolved: { at: string; note: string } | null
}

function isReport(value: unknown): value is DevFeedbackReport {
  return (
    jsonObject(value) &&
    value.schema === 1 &&
    jsonString(value.id) &&
    ID.test(value.id) &&
    jsonString(value.createdAt) &&
    jsonString(value.message) &&
    jsonString(value.route) &&
    Array.isArray(value.elements) &&
    value.elements.every(
      (element: unknown) =>
        jsonObject(element) &&
        jsonString(element.tag) &&
        jsonArray(element.components, jsonString),
    ) &&
    jsonArray(value.marks, jsonObject) &&
    Array.isArray(value.errors) &&
    value.errors.every(
      (error: unknown) =>
        jsonObject(error) && jsonString(error.message) && jsonString(error.at),
    ) &&
    jsonObject(value.device) &&
    jsonObject(value.app)
  )
}

export function feedbackRoot(root: string) {
  return join(root, '.one/feedback')
}

// POST /__one/feedback from the dev menu: { report, screenshot: base64 png | null }
export async function receiveFeedback(request: Request, root: string): Promise<Response> {
  if (request.method !== 'POST') return new Response(null, { status: 405 })
  if (!isSameOriginDevRequest(request)) return new Response(null, { status: 403 })
  if (
    request.headers.get('content-type')?.split(';', 1)[0].trim().toLowerCase() !==
    'application/json'
  )
    return new Response(null, { status: 415 })
  if (!request.body) return new Response(null, { status: 400 })
  const reader = request.body.getReader()
  const decoder = new TextDecoder()
  let bytes = 0
  let text = ''
  try {
    for (let chunk = await reader.read(); !chunk.done; chunk = await reader.read()) {
      bytes += chunk.value.byteLength
      if (bytes > MAX_BODY_BYTES) {
        await reader.cancel()
        return new Response('feedback too large', { status: 413 })
      }
      text += decoder.decode(chunk.value, { stream: true })
    }
  } catch {
    return new Response(null, { status: 400 })
  } finally {
    reader.releaseLock()
  }
  const body = parseJsonObject(text + decoder.decode())
  if (!body || !isReport(body.report))
    return new Response('expected { report, screenshot }', { status: 400 })
  const screenshot = body.screenshot
  if (screenshot !== null && !jsonString(screenshot))
    return new Response('screenshot must be base64 png or null', { status: 400 })
  const folder = join(feedbackRoot(root), body.report.id)
  await mkdir(folder, { recursive: true })
  if (screenshot)
    await writeFile(join(folder, 'screenshot.png'), Buffer.from(screenshot, 'base64'))
  // the report lands last, so a reader never sees it before its screenshot
  await writeFile(join(folder, 'report.json.tmp'), JSON.stringify(body.report, null, 2))
  await rename(join(folder, 'report.json.tmp'), join(folder, 'report.json'))
  console.log(`feedback ${body.report.id}: ${body.report.message || '(marks only)'}`)
  return new Response(null, { status: 204 })
}

async function readEntry(folder: string): Promise<FeedbackEntry | null> {
  const file = join(folder, 'report.json')
  if (!existsSync(file)) return null
  const report: unknown = JSON.parse(await readFile(file, 'utf8'))
  if (!isReport(report)) return null
  const resolvedFile = join(folder, 'resolved.json')
  const resolved: unknown = existsSync(resolvedFile)
    ? JSON.parse(await readFile(resolvedFile, 'utf8'))
    : null
  const screenshot = join(folder, 'screenshot.png')
  return {
    report,
    folder,
    screenshot: existsSync(screenshot) ? screenshot : null,
    resolved:
      jsonObject(resolved) && jsonString(resolved.at) && jsonString(resolved.note)
        ? { at: resolved.at, note: resolved.note }
        : null,
  }
}

// newest first
export async function listFeedback(root: string): Promise<FeedbackEntry[]> {
  const base = feedbackRoot(root)
  if (!existsSync(base)) return []
  const entries = await Promise.all(
    (await readdir(base))
      .filter((id) => ID.test(id))
      .map((id) => readEntry(join(base, id))),
  )
  return entries
    .filter((entry) => entry !== null)
    .sort((a, b) => b.report.createdAt.localeCompare(a.report.createdAt))
}

export async function getFeedback(root: string, id: string): Promise<FeedbackEntry> {
  const entry = ID.test(id) ? await readEntry(join(feedbackRoot(root), id)) : null
  if (!entry) throw new Error(`no feedback ${id} in ${feedbackRoot(root)}`)
  return entry
}

export async function resolveFeedback(root: string, id: string, note: string) {
  const entry = await getFeedback(root, id)
  await writeFile(
    join(entry.folder, 'resolved.json'),
    JSON.stringify({ at: new Date().toISOString(), note }, null, 2),
  )
}

// a short plain-text view for terminals and agents
export function describeFeedback({ report, screenshot, resolved }: FeedbackEntry) {
  const lines = [
    `${report.id}  ${report.createdAt}${resolved ? `  resolved: ${resolved.note}` : ''}`,
    `message: ${report.message || '(none)'}${report.dictated ? ' (dictated)' : ''}`,
    `route: ${report.route}`,
    `app: ${[report.app.id, report.app.version, report.app.build].filter(Boolean).join(' ')} on ${report.device.platform} ${report.device.width}x${report.device.height}@${report.device.scale}x`,
  ]
  for (const element of report.elements) {
    const name = [element.label, element.text].filter(Boolean).join(' | ')
    const where = element.components.length ? ` in ${element.components.join(' < ')}` : ''
    const ids = [
      element.id && `#${element.id}`,
      element.testId && `testid=${element.testId}`,
    ]
      .filter(Boolean)
      .join(' ')
    lines.push(
      `marked: <${element.tag}>${ids ? ` ${ids}` : ''} ${name}${where}`.trimEnd(),
    )
  }
  for (const error of report.errors)
    lines.push(`error ${error.at}: ${error.message.split('\n')[0]}`)
  if (screenshot) lines.push(`screenshot: ${screenshot}`)
  return lines.join('\n')
}
