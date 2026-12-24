import { Children, isValidElement } from 'react'
import { InsideContainer, assertOneNativeChildren } from '../containerShared.native'
import {
  swipeActionsEdges,
  type SwipeActionsActionsProps,
  type SwipeActionsProps,
} from '../groupTypes'
import NativeSwipeActionsActions from '../specs/OneNativeSwipeActionsActionsNativeComponent.native'
import NativeSwipeActions from '../specs/OneNativeSwipeActionsNativeComponent.native'

export function SwipeActionsActions({
  edge = 'trailing',
  allowsFullSwipe = true,
  children,
  style,
  ...props
}: SwipeActionsActionsProps) {
  if (!swipeActionsEdges.includes(edge))
    throw new Error(
      `iOS.SwipeActions edge must be one of ${swipeActionsEdges.join(', ')}`,
    )
  assertOneNativeChildren(children, 'iOS.SwipeActions.Actions')
  return (
    <NativeSwipeActionsActions
      {...props}
      style={style}
      edge={edge}
      allowsFullSwipe={allowsFullSwipe}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeSwipeActionsActions>
  )
}

function SwipeActionsFn({ children, style, ...props }: SwipeActionsProps) {
  const edges = Children.toArray(children).flatMap((child) =>
    isValidElement<SwipeActionsActionsProps>(child) && child.type === SwipeActionsActions
      ? [child.props.edge ?? 'trailing']
      : [],
  )
  if (new Set(edges).size !== edges.length)
    throw new Error('iOS.SwipeActions takes at most one Actions group per edge')
  assertOneNativeChildren(children, 'iOS.SwipeActions')
  return (
    <NativeSwipeActions {...props} style={[{ alignSelf: 'stretch' }, style]}>
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeSwipeActions>
  )
}

export const SwipeActions = Object.assign(SwipeActionsFn, {
  Actions: SwipeActionsActions,
})
