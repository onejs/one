import { useCallback, useLayoutEffect, useRef } from 'react'
import type { CSSProperties } from '../jsx'
import type { ScrollEvent } from '../platform/Scroll'

type Edges = { onStartReached?: () => void; onEndReached?: () => void }
type Inset = { top?: number; bottom?: number } | undefined

// a list that follows its end starts there: content shorter than the viewport sits at the end
export const followEndContent = {
  flexGrow: 1,
  justifyContent: 'flex-end',
} satisfies CSSProperties

// the reader's distances to the start and end of the scroll range
export function edgeDistances(
  { offset, viewport, content }: Pick<ScrollEvent, 'offset' | 'viewport' | 'content'>,
  inset: Inset,
) {
  return {
    fromStart: offset.y + (inset?.top ?? 0),
    fromEnd: content.height + (inset?.bottom ?? 0) - viewport.height - offset.y,
    viewport: viewport.height,
  }
}

// an edge fires when the reader comes within half a viewport of it, once per
// approach and list length: it fires again after the reader goes a viewport
// away, or after rows land while the reader is still near it
export function useListEdges(edges: Edges, count: number) {
  const latest = useRef({ edges, count })
  const fired = useRef({ start: -1, end: -1 })
  useLayoutEffect(() => {
    latest.current = { edges, count }
  })
  return useCallback(
    ({ fromStart, fromEnd, viewport }: ReturnType<typeof edgeDistances>) => {
      const { edges, count } = latest.current
      if (!viewport || !count) return
      if (fromStart > viewport) fired.current.start = -1
      if (fromEnd > viewport) fired.current.end = -1
      if (
        edges.onStartReached &&
        fromStart <= viewport / 2 &&
        fired.current.start !== count
      ) {
        fired.current.start = count
        edges.onStartReached()
      }
      if (edges.onEndReached && fromEnd <= viewport / 2 && fired.current.end !== count) {
        fired.current.end = count
        edges.onEndReached()
      }
    },
    [],
  )
}
