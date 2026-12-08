import { useEffect, useRef, type RefObject } from 'react'
import type { CSSProperties } from '../../jsx'

// a custom control carries its value into a form through an input kept out of
// sight; the control stays the thing users and assistive tech reach
export const VISUALLY_HIDDEN: CSSProperties = {
  position: 'absolute',
  width: 1,
  height: 1,
  margin: -1,
  padding: 0,
  border: 0,
  opacity: 0,
  overflow: 'hidden',
  clipPath: 'inset(50%)',
  whiteSpace: 'nowrap',
  pointerEvents: 'none',
}

// runs `onReset` when the form that owns `input` resets
export function useFormReset(
  input: RefObject<{
    form?: HTMLFormElement | null
    closest?(selector: string): Element | null
  } | null>,
  onReset: () => void,
) {
  const latest = useRef(onReset)
  useEffect(() => {
    latest.current = onReset
  })
  useEffect(() => {
    const element = input.current
    const owner = element?.form ?? element?.closest?.('form')
    if (!owner) return
    const reset = () => latest.current()
    owner.addEventListener('reset', reset)
    return () => owner.removeEventListener('reset', reset)
  }, [input])
}
