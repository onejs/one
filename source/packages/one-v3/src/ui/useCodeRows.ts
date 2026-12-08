import { useMemo, useSyncExternalStore } from 'react'
import { diffFiles, parseUnifiedDiff } from '../code/diff'
import {
  getCodeHighlighter,
  getInitialCodeHighlighter,
  subscribeCodeHighlighter,
} from '../code/highlighter'
import { buildDiffRows } from './codeRows'

const useHighlighter = () =>
  useSyncExternalStore(
    subscribeCodeHighlighter,
    getCodeHighlighter,
    getInitialCodeHighlighter,
  )

export function useCodeRows(source: string, language: string | undefined) {
  const tokenize = useHighlighter()
  return useMemo(
    () => tokenize(source.replace(/\n$/, ''), language),
    [tokenize, source, language],
  )
}

export function useDiffRows(
  patch: string | undefined,
  old: string,
  next: string,
  context: number,
  language: string | undefined,
  layout: 'stacked' | 'split',
) {
  const tokenize = useHighlighter()
  const hunks = useMemo(
    () =>
      patch !== undefined ? parseUnifiedDiff(patch) : diffFiles(old, next, { context }),
    [patch, old, next, context],
  )
  return useMemo(
    () => buildDiffRows(hunks, layout, (source) => tokenize(source, language)[0] ?? []),
    [tokenize, hunks, layout, language],
  )
}
