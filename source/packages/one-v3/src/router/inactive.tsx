import {
  Activity,
  createContext,
  useCallback,
  useContext,
  useId,
  useLayoutEffect,
  useMemo,
  useState,
  type ReactNode,
} from 'react'

export type InactiveMode = 'keep' | 'pause' | 'unmount'

export interface InactiveBoundaryProps {
  hidden: boolean
  inactive?: InactiveMode
  children?: ReactNode
}

interface BoundaryContextValue {
  hidden: boolean
  request(id: string, mode: InactiveMode): () => void
}

const BoundaryContext = /* @__PURE__ */ createContext<BoundaryContextValue | null>(null)

const retention: Record<InactiveMode, number> = { unmount: 0, pause: 1, keep: 2 }
const noRequests: ReadonlyMap<string, InactiveMode> = new Map()

// paused boundaries in the order they hid, so a memory warning releases the oldest first
const paused = new Map<symbol, () => void>()

declare global {
  var peachMemoryWarning: (() => void) | undefined
}

globalThis.peachMemoryWarning = () => {
  for (const [key, release] of [...paused]) {
    paused.delete(key)
    release()
  }
}

export function useInactive(mode?: InactiveMode): { hidden: boolean } {
  const boundary = useContext(BoundaryContext)
  const id = useId()
  const request = boundary?.request
  useLayoutEffect(() => {
    if (request && mode) return request(id, mode)
  }, [request, id, mode])
  return { hidden: boundary?.hidden ?? false }
}

function useBoundary(hidden: boolean, inactive: InactiveMode) {
  const parent = useContext(BoundaryContext)
  const [requests, setRequests] = useState(noRequests)
  const request = useCallback((id: string, mode: InactiveMode) => {
    setRequests((previous) =>
      previous.get(id) === mode ? previous : new Map(previous).set(id, mode),
    )
    return () =>
      setRequests((previous) => {
        if (!previous.has(id)) return previous
        const next = new Map(previous)
        next.delete(id)
        return next
      })
  }, [])
  let requested: InactiveMode | undefined
  for (const mode of requests.values())
    if (!requested || retention[mode] > retention[requested]) requested = mode
  // while this boundary shows, the boundary above it is the one that would hide its content
  useInactive(hidden ? undefined : requested)
  const live = requested ?? inactive
  // a paused subtree drops its requests as it hides, so the mode at hide time holds
  const [held, setHeld] = useState<InactiveMode | null>(null)
  const [released, setReleased] = useState(false)
  if (hidden && held === null) setHeld(live)
  if (!hidden && held !== null) setHeld(null)
  if (!hidden && released) setReleased(false)
  const mode = hidden ? (held ?? live) : live
  useLayoutEffect(() => {
    if (!hidden || mode !== 'pause' || released) return
    const key = Symbol()
    paused.set(key, () => setReleased(true))
    return () => {
      paused.delete(key)
    }
  }, [hidden, mode, released])
  const value = useMemo(
    () => ({ hidden: hidden || (parent?.hidden ?? false), request }),
    [hidden, parent?.hidden, request],
  )
  return { value, mode, mounted: !hidden || (mode !== 'unmount' && !released) }
}

/** Keeps, pauses or unmounts its children while `hidden`, as a hidden screen does. */
export function InactiveBoundary({
  hidden,
  inactive = 'pause',
  children,
}: InactiveBoundaryProps) {
  const { value, mode, mounted } = useBoundary(hidden, inactive)
  return (
    <BoundaryContext value={value}>
      <Activity mode={hidden && mode === 'pause' ? 'hidden' : 'visible'}>
        {mounted && (
          <div style={{ display: hidden && mode === 'keep' ? 'none' : 'contents' }}>
            {children}
          </div>
        )}
      </Activity>
    </BoundaryContext>
  )
}

/** An InactiveBoundary for a host whose native container already hides inactive content. */
export function HostInactiveBoundary({
  hidden,
  inactive = 'pause',
  children,
}: InactiveBoundaryProps) {
  const { value, mode, mounted } = useBoundary(hidden, inactive)
  return (
    <BoundaryContext value={value}>
      <Activity mode={hidden && mode === 'pause' ? 'hidden' : 'visible'}>
        {mounted && children}
      </Activity>
    </BoundaryContext>
  )
}
