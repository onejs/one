import { Children, Fragment, isValidElement, type ReactNode } from 'react'
import type { SFSymbolName } from '../platform/types'

export type SwipeEdge = 'leading' | 'trailing'

export type SwipeableActionsProps = {
  edge: SwipeEdge
  // a swipe past the row's width runs the first action, as uikit's performsFirstActionWithFullSwipe
  fullSwipe?: boolean
  children?: ReactNode
}

export type SwipeableActionProps = {
  children: string
  color?: string
  destructive?: boolean
  // the skin role that draws the action's button on web; UIKit draws its own
  skin?: string
  // the SF Symbol UIKit draws in place of the title, which stays its accessibility label
  ios?: { icon: SFSymbolName }
  onAction(): void
}

export type SwipeableAction = Omit<SwipeableActionProps, 'children'> & { title: string }

// Root reads its Actions as data, so they must be its direct elements, never inside a component
export function readSwipeable(
  children: ReactNode,
  Actions: (props: SwipeableActionsProps) => null,
  Action: (props: SwipeableActionProps) => null,
) {
  const edges: Record<SwipeEdge, { actions: SwipeableAction[]; fullSwipe: boolean }> = {
    leading: { actions: [], fullSwipe: true },
    trailing: { actions: [], fullSwipe: true },
  }
  const row: ReactNode[] = []
  for (const child of flatten(children)) {
    if (!isValidElement<SwipeableActionsProps>(child) || child.type !== Actions) {
      row.push(child)
      continue
    }
    const edge = edges[child.props.edge]
    edge.fullSwipe = child.props.fullSwipe ?? true
    for (const action of flatten(child.props.children)) {
      if (!isValidElement<SwipeableActionProps>(action) || action.type !== Action)
        throw new Error('Swipeable.Actions holds only Swipeable.Action elements')
      const { children: title, ...rest } = action.props
      edge.actions.push({ title, ...rest })
    }
  }
  return { edges, row }
}

function flatten(children: ReactNode): ReactNode[] {
  return Children.toArray(children).flatMap((child) =>
    isValidElement<{ children?: ReactNode }>(child) && child.type === Fragment
      ? flatten(child.props.children)
      : [child],
  )
}
