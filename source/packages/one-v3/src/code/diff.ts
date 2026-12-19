import type { DiffHunk, DiffLine, DiffOptions, DiffSpan } from './types'

type Op = {
  type: 'context' | 'add' | 'delete'
  text: string
  oldLine?: number
  newLine?: number
}

function splitLines(content: string): string[] {
  if (!content) return []
  const normalized = content.replace(/\r\n?/g, '\n')
  const lines = normalized.split('\n')
  if (lines.length > 0 && lines[lines.length - 1] === '') lines.pop()
  return lines
}

// O((N + M) * D) Myers shortest edit script for line diffs
function myersDiff(a: readonly string[], b: readonly string[]): Op[] {
  const n = a.length
  const m = b.length
  if (n === 0 && m === 0) return []
  if (n === 0) return b.map((text, i) => ({ type: 'add', text, newLine: i + 1 }))
  if (m === 0) return a.map((text, i) => ({ type: 'delete', text, oldLine: i + 1 }))

  const max = n + m
  const offset = max
  let v = new Int32Array(2 * max + 1)
  const trace: Int32Array[] = []

  let foundD = max
  for (let d = 0; d <= max; d++) {
    trace.push(v.slice())
    for (let k = -d; k <= d; k += 2) {
      let x: number
      if (k === -d || (k !== d && v[offset + k - 1]! < v[offset + k + 1]!)) {
        x = v[offset + k + 1]!
      } else {
        x = v[offset + k - 1]! + 1
      }
      let y = x - k
      while (x < n && y < m && a[x] === b[y]) {
        x++
        y++
      }
      v[offset + k] = x
      if (x >= n && y >= m) {
        foundD = d
        break
      }
    }
    if (foundD !== max) break
  }

  const ops: Op[] = []
  let x = n
  let y = m
  for (let d = foundD; d > 0; d--) {
    const prev = trace[d]!
    const k = x - y
    const prevK =
      k === -d || (k !== d && prev[offset + k - 1]! < prev[offset + k + 1]!)
        ? k + 1
        : k - 1
    const prevX = prev[offset + prevK]!
    const prevY = prevX - prevK

    while (x > prevX && y > prevY) {
      ops.push({ type: 'context', text: a[x - 1]!, oldLine: x, newLine: y })
      x--
      y--
    }
    if (x === prevX) {
      ops.push({ type: 'add', text: b[y - 1]!, newLine: y })
      y--
    } else {
      ops.push({ type: 'delete', text: a[x - 1]!, oldLine: x })
      x--
    }
  }
  while (x > 0 && y > 0) {
    ops.push({ type: 'context', text: a[x - 1]!, oldLine: x, newLine: y })
    x--
    y--
  }
  ops.reverse()
  return ops
}

function tokenizeWords(line: string): string[] {
  const parts: string[] = []
  let i = 0
  while (i < line.length) {
    const start = i
    const ch = line.charCodeAt(i)
    const isWord =
      (ch >= 65 && ch <= 90) ||
      (ch >= 97 && ch <= 122) ||
      (ch >= 48 && ch <= 57) ||
      ch === 95
    if (isWord) {
      while (i < line.length) {
        const c = line.charCodeAt(i)
        if (
          !(
            (c >= 65 && c <= 90) ||
            (c >= 97 && c <= 122) ||
            (c >= 48 && c <= 57) ||
            c === 95
          )
        )
          break
        i++
      }
    } else if (ch === 32 || ch === 9) {
      while (i < line.length && (line.charCodeAt(i) === 32 || line.charCodeAt(i) === 9))
        i++
    } else {
      i++
    }
    parts.push(line.slice(start, i))
  }
  return parts
}

function pushSpan(spans: DiffSpan[], text: string, changed: boolean) {
  if (!text) return
  const prev = spans[spans.length - 1]
  if (prev && prev.changed === changed) prev.text += text
  else spans.push({ text, changed })
}

function computeIntraline(oldText: string, newText: string): [DiffSpan[], DiffSpan[]] {
  const a = tokenizeWords(oldText)
  const b = tokenizeWords(newText)
  if (a.length + b.length > 400) {
    return [[{ text: oldText, changed: true }], [{ text: newText, changed: true }]]
  }
  const ops = myersDiff(a, b)
  const oldSpans: DiffSpan[] = []
  const newSpans: DiffSpan[] = []
  for (const op of ops) {
    if (op.type === 'context') {
      pushSpan(oldSpans, op.text, false)
      pushSpan(newSpans, op.text, false)
    } else if (op.type === 'delete') {
      pushSpan(oldSpans, op.text, true)
    } else {
      pushSpan(newSpans, op.text, true)
    }
  }
  return [oldSpans, newSpans]
}

function annotateIntraline(lines: DiffLine[]) {
  for (let i = 0; i < lines.length; ) {
    if (lines[i]!.type !== 'delete') {
      i++
      continue
    }
    const delStart = i
    while (i < lines.length && lines[i]!.type === 'delete') i++
    const addStart = i
    while (i < lines.length && lines[i]!.type === 'add') i++
    const pairCount = Math.min(addStart - delStart, i - addStart)
    for (let k = 0; k < pairCount; k++) {
      const delLine = lines[delStart + k]!
      const addLine = lines[addStart + k]!
      const [oldSpans, newSpans] = computeIntraline(delLine.content, addLine.content)
      delLine.spans = oldSpans
      addLine.spans = newSpans
    }
  }
}

export function diffFiles(
  oldContent: string,
  newContent: string,
  options: DiffOptions = {},
): DiffHunk[] {
  const context = Math.max(0, options.context ?? 3)
  const intraline = options.intraline ?? true
  const oldLines = splitLines(oldContent)
  const newLines = splitLines(newContent)
  const ops = myersDiff(oldLines, newLines)

  const changedIndices: number[] = []
  for (let i = 0; i < ops.length; i++) {
    if (ops[i]!.type !== 'context') changedIndices.push(i)
  }
  if (!changedIndices.length) return []

  // group changed ranges within 2*context of each other into unified hunks
  const ranges: [number, number][] = []
  for (const idx of changedIndices) {
    const start = Math.max(0, idx - context)
    const end = Math.min(ops.length, idx + context + 1)
    const last = ranges[ranges.length - 1]
    if (last && start <= last[1]) last[1] = Math.max(last[1], end)
    else ranges.push([start, end])
  }

  return ranges.map(([start, end]) => {
    const slice = ops.slice(start, end)
    const lines: DiffLine[] = slice.map((op) => ({
      type: op.type,
      content: op.text,
      oldLine: op.oldLine,
      newLine: op.newLine,
    }))
    if (intraline) annotateIntraline(lines)
    const firstOld = lines.find((l) => l.oldLine !== undefined)?.oldLine ?? 0
    const firstNew = lines.find((l) => l.newLine !== undefined)?.newLine ?? 0
    const oldCount = lines.filter((l) => l.type !== 'add').length
    const newCount = lines.filter((l) => l.type !== 'delete').length
    return {
      header: `@@ -${firstOld},${oldCount} +${firstNew},${newCount} @@`,
      oldStart: firstOld,
      oldCount,
      newStart: firstNew,
      newCount,
      lines,
    }
  })
}

export function parseUnifiedDiff(
  patch: string,
  options: Pick<DiffOptions, 'intraline'> = {},
): DiffHunk[] {
  const intraline = options.intraline ?? true
  const rawLines = patch.replace(/\r\n?/g, '\n').split('\n')
  const hunks: DiffHunk[] = []
  let current: DiffHunk | null = null
  let oldLine = 0
  let newLine = 0

  for (const raw of rawLines) {
    const hunkMatch = /^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@(.*)$/.exec(raw)
    if (hunkMatch) {
      if (current && intraline) annotateIntraline(current.lines)
      oldLine = Number(hunkMatch[1])
      newLine = Number(hunkMatch[3])
      current = {
        header: raw,
        oldStart: oldLine,
        oldCount: hunkMatch[2] === undefined ? 1 : Number(hunkMatch[2]),
        newStart: newLine,
        newCount: hunkMatch[4] === undefined ? 1 : Number(hunkMatch[4]),
        lines: [],
      }
      hunks.push(current)
      continue
    }
    // diff's "\\ No newline at end of file" ends the line before it without a newline
    if (raw.startsWith('\\')) {
      const last = current?.lines.at(-1)
      if (current && last)
        current.lines[current.lines.length - 1] = { ...last, noNewlineAtEnd: true }
      continue
    }
    if (
      !current ||
      (oldLine >= current.oldStart + current.oldCount &&
        newLine >= current.newStart + current.newCount)
    ) {
      continue
    }
    if (raw.startsWith('+')) {
      current.lines.push({ type: 'add', content: raw.slice(1), newLine: newLine++ })
    } else if (raw.startsWith('-')) {
      current.lines.push({ type: 'delete', content: raw.slice(1), oldLine: oldLine++ })
    } else if (raw.startsWith(' ') || raw === '') {
      current.lines.push({
        type: 'context',
        content: raw.slice(1),
        oldLine: oldLine++,
        newLine: newLine++,
      })
    }
  }
  if (current && intraline) annotateIntraline(current.lines)
  return hunks
}
