import NativeSwipeActions from '../platform/specs/OneNativeSwipeableNativeComponent.native'
import {
  readSwipeable,
  type SwipeableActionProps,
  type SwipeableActionsProps,
} from './swipeableTypes'
import type { ReactNode } from 'react'

// ios: uikit's own swipe actions on the row (PeachSwipeActions), so the reveal, full swipe,
// haptics and closing when the list scrolls or another row opens are the system's

export function Root({ children }: { children: ReactNode }) {
  const { edges, row } = readSwipeable(children, Actions, Action)
  return (
    <NativeSwipeActions
      leading={edges.leading.actions}
      trailing={edges.trailing.actions}
      fullSwipe={{ leading: edges.leading.fullSwipe, trailing: edges.trailing.fullSwipe }}
      onAction={(edge, index) => edges[edge].actions[index]?.onAction()}
    >
      {row}
    </NativeSwipeActions>
  )
}

// read by Root
export function Actions(_: SwipeableActionsProps) {
  return null
}

export function Action(_: SwipeableActionProps) {
  return null
}
