const frequency = 4 * Math.PI
const frames = new WeakMap<HTMLElement, number>()

export function isSeekingScrollEnd(view: HTMLElement) {
  return frames.has(view)
}

export function stopScrollEndSeek(view: HTMLElement) {
  const frame = frames.get(view)
  if (frame !== undefined) cancelAnimationFrame(frame)
  frames.delete(view)
}

export function seekScrollEnd(
  view: HTMLElement,
  horizontal: boolean,
  animated: boolean,
  cover?: () => boolean,
) {
  if (animated && frames.has(view)) return
  const read = () => (horizontal ? view.scrollLeft : view.scrollTop)
  const viewport = () => (horizontal ? view.clientWidth : view.clientHeight)
  const end = () =>
    Math.max(0, (horizontal ? view.scrollWidth : view.scrollHeight) - viewport())
  const show = (position: number) => {
    view.scrollTo({
      ...(horizontal ? { left: position } : { top: position }),
      behavior: 'instant',
    })
  }
  if (!animated) {
    stopScrollEndSeek(view)
    show(end())
    cover?.()
    return
  }

  let position = read()
  let shown = position
  let lastTime = performance.now()
  let velocity = 0
  let fresh = true
  let coverUntil: number | undefined
  const advance = (time: number) => {
    const goal = end()
    const elapsed = Math.max(0, (time - lastTime) / 1000)
    lastTime = time
    position += read() - shown
    if (fresh && goal - position > 1.5 * viewport()) {
      position = goal - 0.5 * viewport()
      coverUntil = time + 250
    } else if (coverUntil !== undefined) {
      if (time >= coverUntil || !cover || cover()) {
        coverUntil = undefined
        velocity = frequency * (goal - position)
      }
    } else {
      const distance = position - goal
      const drive = velocity + frequency * distance
      const decay = Math.exp(-frequency * elapsed)
      const next = (distance + drive * elapsed) * decay
      velocity = (velocity - frequency * drive * elapsed) * decay
      if (Math.abs(next) < 0.25 && Math.abs(velocity) < 30) {
        show(goal)
        frames.delete(view)
        return
      }
      position = goal + next
    }
    show(position)
    if (fresh) cover?.()
    fresh = false
    shown = read()
    frames.set(view, requestAnimationFrame(advance))
  }
  frames.set(view, requestAnimationFrame(advance))
}
