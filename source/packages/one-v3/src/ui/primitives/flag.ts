import { useRef, useState } from 'react'

// a flag that handlers set and read, never read while rendering
export function useFlag() {
  const flag = useRef(false)
  const [api] = useState(() => ({
    set: (value: boolean) => {
      flag.current = value
    },
    take: () => {
      const was = flag.current
      flag.current = false
      return was
    },
  }))
  return api
}
