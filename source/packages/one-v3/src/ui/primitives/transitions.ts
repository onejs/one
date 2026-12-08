// exit is detected, never timed: resolves once every finite animation or
// transition running on the element or inside it has finished. an exit is the
// app's own css, such as a discrete `display` or `overlay` transition. a paused
// animation, or one a scroll drives, never finishes on its own, so none is awaited
export async function animationsFinished(element: Element) {
  for (;;) {
    const running = element.getAnimations({ subtree: true }).filter((animation) => {
      if (animation.playState !== 'running') return false
      // a scroll or view timeline has a source; the document timeline has none
      if (animation.timeline && 'source' in animation.timeline) return false
      const end = animation.effect?.getComputedTiming().endTime
      return typeof end === 'number' && Number.isFinite(end)
    })
    if (!running.length) return
    const settled = await Promise.allSettled(
      running.map((animation) => animation.finished),
    )
    if (settled.every((result) => result.status === 'fulfilled')) return
  }
}
