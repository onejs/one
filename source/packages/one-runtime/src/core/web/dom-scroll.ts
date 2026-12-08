// DOM scroll and scrollend from the core's scroll events: a box's offset
// changes fire scroll once per frame, and scrollend fires when the host's
// drag, momentum or animated scroll ends, or after an instant scroll
// (plans/one/one-v3/html-api-series-a.md rows 5 and 7)

import { ScrollOrigin, ScrollPhase, type PeachScrollEvent } from '../../web/coreContract'
import type { PeachInstance } from '../../web/react-client'

type Motion = 'idle' | 'drag' | 'released' | 'momentum'
// moved: a scroll event is due; travelled: the offset changed since the last
// scrollend, which only such a sequence fires
type ScrollState = {
  motion: Motion
  moved: boolean | undefined
  travelled: boolean | undefined
  ending: boolean
  queued: boolean
}

const states = new WeakMap<object, ScrollState>()

function state(target: object) {
  let found = states.get(target)
  if (!found)
    states.set(
      target,
      (found = {
        motion: 'idle',
        moved: undefined,
        travelled: undefined,
        ending: false,
        queued: false,
      }),
    )
  return found
}

// an animated scroll the host runs ends with its momentum end, as UIKit
// reports setContentOffset:animated:
export function scrollAnimationStarted(target: object) {
  state(target).motion = 'momentum'
}

export function domScrollPhase(
  target: PeachInstance,
  event: PeachScrollEvent,
  fire: (type: 'scroll' | 'scrollend', userInitiated: boolean) => void,
) {
  const layoutCorrection = event.origin === ScrollOrigin.layoutCorrection
  if (layoutCorrection && event.phase !== ScrollPhase.moved) return
  const current = state(target)
  switch (event.phase) {
    case ScrollPhase.dragBegan:
      current.motion = 'drag'
      break
    // a release that starts no deceleration in the same host turn ends there
    case ScrollPhase.dragEnded:
      current.motion = 'released'
      break
    case ScrollPhase.momentumBegan:
      current.motion = 'momentum'
      break
    case ScrollPhase.momentumEnded:
      current.motion = 'idle'
      current.ending = true
      break
    case ScrollPhase.moved:
      current.moved = event.origin === ScrollOrigin.user
      if (!layoutCorrection) {
        current.travelled = current.moved
        if (current.motion === 'idle') current.ending = true
      }
      break
    default:
      return
  }
  if (current.queued) return
  current.queued = true
  queueMicrotask(() => {
    current.queued = false
    if (current.motion === 'released') {
      current.motion = 'idle'
      current.ending = true
    }
    const { moved, ending, travelled } = current
    current.moved = undefined
    if (ending) {
      current.ending = false
      current.travelled = undefined
    }
    if (moved !== undefined) fire('scroll', moved)
    if (ending && travelled !== undefined) fire('scrollend', travelled)
  })
}
