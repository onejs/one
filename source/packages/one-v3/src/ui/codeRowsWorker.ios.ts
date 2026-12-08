import { diffFiles, parseUnifiedDiff } from '../code/diff'
import { scanCodeLines } from '../code/scanner'
import { buildDiffRows } from './codeRows'

export async function tokenizeFile(source: string, language: string | undefined) {
  'use background'
  return scanCodeLines(source.replace(/\n$/, ''), language)
}

export async function prepareDiffRows(
  patch: string | undefined,
  old: string,
  next: string,
  context: number,
  language: string | undefined,
  layout: 'stacked' | 'split',
) {
  'use background'
  const hunks =
    patch !== undefined ? parseUnifiedDiff(patch) : diffFiles(old, next, { context })
  return buildDiffRows(
    hunks,
    layout,
    (source) => scanCodeLines(source, language)[0] ?? [],
  )
}
