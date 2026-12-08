import { useCallback } from 'react'
import type { Ref, RefCallback } from 'react'

function assignRef<T>(ref: Ref<T>, value: T | null) {
  if (typeof ref === 'function') {
    ref(value)
  } else if (ref) {
    ref.current = value
  }
}

const useCombinedRef = <T>(first: Ref<T>, second: Ref<T>): RefCallback<T> => {
  return useCallback(
    (value: T | null) => {
      assignRef(first, value)
      assignRef(second, value)
    },
    [first, second],
  )
}

export default useCombinedRef
