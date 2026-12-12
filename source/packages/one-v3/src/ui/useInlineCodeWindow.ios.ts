import { startTransition, useCallback, useState } from 'react'
import type { InlineCodeWindow } from './useInlineCodeWindow'

const rowsPerFrame = 6

function rowAt(offsets: number | readonly number[], count: number, y: number) {
  if (typeof offsets === 'number')
    return Math.max(0, Math.min(count, Math.floor(y / offsets)))
  let low = 0
  let high = count
  while (low < high) {
    const middle = (low + high) >>> 1
    if (offsets[middle + 1]! <= y) low = middle + 1
    else high = middle
  }
  return low
}

export function useInlineCodeWindow(
  count: number,
  offsets: number | readonly number[] | null,
): InlineCodeWindow {
  const [range, setRange] = useState({ first: 0, end: 0 })
  const attach = useCallback(
    (body: HTMLDivElement | null) => {
      if (!body || offsets === null || count <= 40) return
      let frame: number | undefined
      let scroll: HTMLElement | null = null
      let content: Element | null = null
      let origin = 0
      let height = 0
      let scheduled = { first: 0, end: 0 }

      function update() {
        if (offsets === null) return
        frame = undefined
        const y = (scroll?.scrollTop ?? 0) - origin
        const overscan = height / 2
        const wantedFirst = rowAt(offsets, count, y - overscan)
        const wantedEnd = endAt(y + height + overscan)
        const visibleFirst = rowAt(offsets, count, y)
        const visibleEnd = endAt(y + height)
        const current = scheduled
        const overlaps = current.end > wantedFirst && current.first < wantedEnd
        let first = overlaps ? Math.max(wantedFirst, current.first) : visibleFirst
        let end = overlaps ? Math.min(wantedEnd, current.end) : visibleFirst
        if (end < visibleEnd || (first <= visibleFirst && end < wantedEnd)) {
          end = Math.min(wantedEnd, end + rowsPerFrame)
        } else {
          first = Math.max(wantedFirst, first - rowsPerFrame)
        }
        if (first !== current.first || end !== current.end) {
          const next = { first, end }
          scheduled = next
          startTransition(() => setRange(next))
        }
        if (first > wantedFirst || end < wantedEnd) requestUpdate()
      }

      function endAt(y: number) {
        return offsets === null || y <= 0
          ? 0
          : Math.min(count, rowAt(offsets, count, y) + 1)
      }

      function requestUpdate() {
        if (frame === undefined) frame = requestAnimationFrame(update)
      }

      function measure() {
        if (!body) return
        positions.disconnect()
        let parent = body.parentElement
        while (parent && parent.scrollHeight <= parent.clientHeight + 1)
          parent = parent.parentElement
        if (parent !== scroll) {
          scroll?.removeEventListener('scroll', requestUpdate)
          if (scroll) observer.unobserve(scroll)
          if (content) observer.unobserve(content)
          scroll = parent
          content = scroll?.firstElementChild ?? null
          if (scroll) {
            observer.observe(scroll)
            scroll.addEventListener('scroll', requestUpdate)
          }
          if (content) observer.observe(content)
        }
        height = scroll?.clientHeight || window.innerHeight
        positions.observe(body)
        if (scroll) positions.observe(scroll)
      }

      // a list places its rows outside the layout offsets. sample both boxes together.
      const positions = new IntersectionObserver((entries) => {
        positions.disconnect()
        const row = entries.find((entry) => entry.target === body)
        const parent = entries.find((entry) => entry.target === scroll)
        if (!row || (scroll && !parent)) return
        origin =
          row.boundingClientRect.top -
          (scroll && parent
            ? parent.boundingClientRect.top + scroll.clientTop - scroll.scrollTop
            : 0)
        requestUpdate()
      })
      const observer = new ResizeObserver(measure)
      observer.observe(body)
      return () => {
        if (frame !== undefined) cancelAnimationFrame(frame)
        positions.disconnect()
        scroll?.removeEventListener('scroll', requestUpdate)
        observer.disconnect()
      }
    },
    [count, offsets],
  )

  if (offsets === null || count <= 40)
    return [attach, { first: 0, end: count, before: 0, after: 0 }]
  const first = Math.min(range.first, count)
  const end = Math.min(range.end, count)
  const at = (index: number) =>
    typeof offsets === 'number' ? index * offsets : offsets[index]!
  return [attach, { first, end, before: at(first), after: at(count) - at(end) }]
}
