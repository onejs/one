import { Urgent } from '../react-runtime/lanes'
import type { ComponentRender } from '../react-runtime/renderDiagnostics'
import type { DevFeedbackElement, DevRenderSummary } from './types'

declare global {
  var __oneProfilerActive: boolean | 'telemetry' | undefined
  function __peachCall(op: 'renderHighlightsEnabled', enabled: 0 | 1): void
  function __peachCall(op: 'renderHighlights', highlights: string): void
}

const MAX_ELEMENTS = 12
const SAMPLES_PER_MARK = 10

function samplePoints(points: readonly [number, number][]): [number, number][] {
  if (points.length <= SAMPLES_PER_MARK) return points.slice()
  const step = (points.length - 1) / (SAMPLES_PER_MARK - 1)
  return Array.from(
    { length: SAMPLES_PER_MARK },
    (_, index) => points[Math.round(index * step)],
  )
}

// a circle points at what it encloses, so its centre counts as a sample too
function centre(points: readonly [number, number][]): [number, number] {
  let x = 0
  let y = 0
  for (const point of points) {
    x += point[0]
    y += point[1]
  }
  return [x / points.length, y / points.length]
}

function ownText(element: Element) {
  const text = element.textContent?.replace(/\s+/g, ' ').trim()
  return text ? text.slice(0, 160) : undefined
}

// the nearest element that says what it is: a label, an id or its own text
function meaningful(element: Element): Element {
  for (let current: Element | null = element; current; current = current.parentElement) {
    if (
      current.getAttribute('aria-label') ||
      current.getAttribute('data-testid') ||
      current.id ||
      ownText(current)
    )
      return current
  }
  return element
}

export function elementsUnderMarks(
  marks: readonly { points: [number, number][] }[],
  componentOwners: (nodes: readonly object[]) => Map<object, string[]>,
): DevFeedbackElement[] {
  const found: Element[] = []
  for (const mark of marks) {
    if (!mark.points.length) continue
    for (const [x, y] of [centre(mark.points), ...samplePoints(mark.points)]) {
      const hit = document.elementFromPoint(x, y)
      if (!hit) continue
      const element = meaningful(hit)
      if (!found.includes(element)) found.push(element)
      if (found.length >= MAX_ELEMENTS) break
    }
  }
  const owners = componentOwners(found)
  return found.map((element) => {
    const rect = element.getBoundingClientRect()
    return {
      tag: element.tagName.toLowerCase(),
      text: ownText(element),
      label: element.getAttribute('aria-label') ?? undefined,
      id: element.id || undefined,
      testId: element.getAttribute('data-testid') ?? undefined,
      components: owners.get(element)?.slice(0, 8) ?? [],
      bounds: { x: rect.x, y: rect.y, width: rect.width, height: rect.height },
    }
  })
}

const MAX_RENDERS = 1024
let capture = false
let highlights = false
const recent: ComponentRender[] = []
let nextRender = 0

export function setDevRenderCapture(enabled: boolean) {
  capture = enabled
}

// a capture, render capture or highlights pay for per-component render tracing; telemetry never does.
export function renderDiagnosticsActive() {
  return globalThis.__oneProfilerActive === true || capture || highlights
}

export function renderHighlightsEnabled() {
  return highlights
}

export function setRenderHighlightsEnabled(enabled: boolean) {
  highlights = enabled
  __peachCall('renderHighlightsEnabled', enabled ? 1 : 0)
}

export function recordDevRenders(
  renders: readonly ComponentRender[],
  interacting: boolean,
) {
  if (!capture && !highlights) return
  for (const render of renders) {
    if (render.lane !== Urgent && render.ms <= 4) continue
    recent[nextRender] =
      interacting && !render.interaction ? { ...render, interaction: true } : render
    nextRender = (nextRender + 1) % MAX_RENDERS
  }
}

export function recentDevRenders(limit = 20): DevRenderSummary[] {
  const groups = new Map<string, DevRenderSummary>()
  for (const {
    name,
    hook,
    trigger,
    lane,
    ms,
    interaction: duringInteraction,
  } of recent) {
    const kind = lane === Urgent ? 'sync' : 'slow'
    const key = JSON.stringify([name, hook, trigger, kind, duringInteraction])
    const row = groups.get(key)
    if (row) {
      row.count++
      row.maxMs = Math.max(row.maxMs, ms)
    } else
      groups.set(key, {
        name,
        hook,
        trigger,
        kind,
        duringInteraction,
        count: 1,
        maxMs: ms,
      })
  }
  return [...groups.values()]
    .sort((a, b) => b.maxMs - a.maxMs || b.count - a.count)
    .slice(0, limit)
    .map((row) => ({ ...row, maxMs: Math.round(row.maxMs * 100) / 100 }))
}

export function clearDevRenders() {
  recent.length = 0
  nextRender = 0
}
