import type { CodeLine, CodeToken, DiffHunk, DiffLine } from '../code/types'

type DiffToken = CodeToken & { changed?: boolean }
export type DiffCell = { line: DiffLine; tokens: DiffToken[] }

type HunkRow = { kind: 'hunk'; key: string; header: string }
export type StackedRow = HunkRow | ({ kind: 'line'; key: string } & DiffCell)
export type SplitRow =
  | HunkRow
  | {
      kind: 'pair'
      key: string
      left?: DiffCell
      right?: DiffCell
    }

export type DiffRows = {
  stacked: StackedRow[]
  split: SplitRow[]
  offsets: number[]
}

export function buildDiffRows(
  hunks: readonly DiffHunk[],
  layout: 'stacked' | 'split',
  tokenize: (source: string) => CodeLine,
): DiffRows {
  const stacked: StackedRow[] = []
  const split: SplitRow[] = []
  const cell = (line: DiffLine): DiffCell => {
    const tokens = tokenize(line.content)
    const spans = line.type === 'context' ? undefined : line.spans
    if (!spans?.some((span) => span.changed)) return { line, tokens }

    const segments: DiffToken[] = []
    let spanIndex = 0
    let spanOffset = 0
    for (const token of tokens) {
      let offset = 0
      while (offset < token.text.length && spanIndex < spans.length) {
        const span = spans[spanIndex]!
        const length = Math.min(token.text.length - offset, span.text.length - spanOffset)
        if (length > 0) {
          segments.push({
            text: token.text.slice(offset, offset + length),
            scope: token.scope,
            changed: span.changed,
          })
        }
        offset += length
        spanOffset += length
        if (spanOffset === span.text.length) {
          spanIndex++
          spanOffset = 0
        }
      }
    }
    return { line, tokens: segments }
  }

  for (let h = 0; h < hunks.length; h++) {
    const { header, lines } = hunks[h]!
    const hunk: HunkRow = { kind: 'hunk', key: `h-${h}`, header }
    if (layout === 'stacked') {
      stacked.push(hunk)
      for (let i = 0; i < lines.length; i++) {
        stacked.push({ kind: 'line', key: `l-${h}-${i}`, ...cell(lines[i]!) })
      }
      continue
    }
    split.push(hunk)
    for (let i = 0; i < lines.length; ) {
      const line = lines[i]!
      if (line.type === 'context') {
        const context = cell(line)
        split.push({ kind: 'pair', key: `p-${h}-${i}`, left: context, right: context })
        i++
        continue
      }
      const start = i
      while (i < lines.length && lines[i]!.type === 'delete') i++
      const added = i
      while (i < lines.length && lines[i]!.type === 'add') i++
      for (let k = 0; k < Math.max(added - start, i - added); k++) {
        split.push({
          kind: 'pair',
          key: `p-${h}-${i}-${k}`,
          left: start + k < added ? cell(lines[start + k]!) : undefined,
          right: added + k < i ? cell(lines[added + k]!) : undefined,
        })
      }
    }
  }
  const offsets = [0]
  for (const row of layout === 'stacked' ? stacked : split) {
    offsets.push(offsets[offsets.length - 1]! + (row.kind === 'hunk' ? 26 : 19))
  }
  return { stacked, split, offsets }
}
