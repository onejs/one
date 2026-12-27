import { startTransition, useEffect, useState } from 'react'
import { prepareDiffRows, tokenizeFile } from './codeRowsWorker.ios'
import type { CodeLine } from '../code/types'
import type { DiffRows } from './codeRows'

// a worker result belongs to the inputs that requested it; until the current inputs settle the hook reports none
type Settled<T> =
  | { inputs: readonly unknown[]; ok: true; value: T }
  | { inputs: readonly unknown[]; ok: false; cause: unknown }

function settledFor<T>(settled: Settled<T> | undefined, inputs: readonly unknown[]) {
  if (
    !settled ||
    !inputs.every((value, index) => Object.is(value, settled.inputs[index]))
  )
    return undefined
  if (!settled.ok) throw settled.cause
  return settled.value
}

function settle<T>(
  request: Promise<T>,
  inputs: readonly unknown[],
  set: (settled: Settled<T>) => void,
) {
  let active = true
  request.then(
    (value) => {
      if (active) startTransition(() => set({ inputs, ok: true, value }))
    },
    (cause) => {
      if (active) set({ inputs, ok: false, cause })
    },
  )
  return () => {
    active = false
  }
}

const emptyCode: CodeLine[] = []
export function useCodeRows(source: string, language: string | undefined) {
  const [settled, setSettled] = useState<Settled<CodeLine[]>>()
  useEffect(
    () => settle(tokenizeFile(source, language), [source, language], setSettled),
    [source, language],
  )
  if (!source) return emptyCode
  return (
    settledFor(settled, [source, language]) ?? (settled?.ok ? settled.value : emptyCode)
  )
}

export function useDiffRows(
  patch: string | undefined,
  old: string,
  next: string,
  context: number,
  language: string | undefined,
  layout: 'stacked' | 'split',
): DiffRows | undefined {
  const [settled, setSettled] = useState<Settled<DiffRows>>()
  useEffect(
    () =>
      settle(
        prepareDiffRows(patch, old, next, context, language, layout),
        [patch, old, next, context, language, layout],
        setSettled,
      ),
    [patch, old, next, context, language, layout],
  )
  return settledFor(settled, [patch, old, next, context, language, layout])
}
