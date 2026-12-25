import { BarAppearanceContext } from '@one/runtime/ios/bar-appearance'
import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import {
  NativeContainerHost as NativeContainer,
  type ContainerEvent,
} from '@one/runtime/ios/native-container'
import { Box } from '@one/runtime/web/react-client'
import { useContext, useLayoutEffect, useRef, type ReactNode } from 'react'
import type { ViewProps } from '@one/runtime/react-native/View'

export type SwipeEdge = 'leading' | 'trailing'
export type SwipeAction = {
  title: string
  color?: string
  destructive?: boolean
  ios?: { icon: string }
}

function sameActions(left: readonly SwipeAction[], right: readonly SwipeAction[]) {
  if (left === right) return true
  if (left.length !== right.length) return false
  for (let i = 0; i < left.length; i++) {
    const a = left[i]!
    const b = right[i]!
    if (
      a.title !== b.title ||
      a.color !== b.color ||
      a.destructive !== b.destructive ||
      a.ios?.icon !== b.ios?.icon
    )
      return false
  }
  return true
}

type Props = {
  leading: readonly SwipeAction[]
  trailing: readonly SwipeAction[]
  fullSwipe: Record<SwipeEdge, boolean>
  children?: ReactNode
  style?: ViewProps['style']
  onAction(edge: SwipeEdge, index: number): void
}

// PeachSwipeActions hosts the one child in a table cell so uikit draws and runs the swipe
export function NativeSwipeActions({
  leading,
  trailing,
  fullSwipe,
  children,
  style,
  onAction,
}: Props) {
  const { processColor } = useContext(BarAppearanceContext)
  const controller = useRef<{ send(spec: ContainerRecord): void }>(null)
  const sent = useRef<{
    leading: readonly SwipeAction[]
    trailing: readonly SwipeAction[]
    fullLeading: boolean
    fullTrailing: boolean
    processColor: typeof processColor
  } | null>(null)
  useLayoutEffect(() => {
    const previous = sent.current
    if (
      previous &&
      previous.processColor === processColor &&
      previous.fullLeading === fullSwipe.leading &&
      previous.fullTrailing === fullSwipe.trailing &&
      sameActions(previous.leading, leading) &&
      sameActions(previous.trailing, trailing)
    ) {
      return
    }
    sent.current = {
      leading,
      trailing,
      fullLeading: fullSwipe.leading,
      fullTrailing: fullSwipe.trailing,
      processColor,
    }
    const out = new ContainerRecord(ContainerKind.swipeActions)
    for (const edge of [leading, trailing]) {
      out.count(edge.length)
      for (const action of edge)
        out
          .string(action.title)
          .color(action.color === undefined ? undefined : processColor(action.color))
          .flag(action.destructive)
          .string(action.ios?.icon)
    }
    controller.current!.send(out.flag(fullSwipe.leading).flag(fullSwipe.trailing))
  })
  return (
    <NativeContainer
      kind="swipeActions"
      controller={controller}
      style={style}
      onEvent={({ event, payload }: ContainerEvent) => {
        if (event !== 'action') return
        const edge = payload.edge === 'leading' ? 'leading' : 'trailing'
        if (typeof payload.index === 'number') onAction(edge, payload.index)
      }}
    >
      <Box>{children}</Box>
    </NativeContainer>
  )
}
