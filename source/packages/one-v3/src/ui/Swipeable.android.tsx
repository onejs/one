import {
  containerListeners,
  sendNativeContainer,
} from '@one/runtime/ios/container-events'
import {
  ContainerKind,
  ContainerRecord,
  sameRecord,
} from '@one/runtime/ios/container-record'
import { nativeCssColor } from '@one/runtime/ios/native-color'
import { PeachInstance } from '@one/runtime/web/react-client'
import { useLayoutEffect, useRef, type ReactNode } from 'react'
import { style } from '../style'
import {
  readSwipeable,
  type SwipeableAction,
  type SwipeableActionProps,
  type SwipeableActionsProps,
} from './swipeableTypes'

const rowLayout = style({ display: 'flex', flexDirection: 'column', minWidth: 0 })

function writeActions(record: ContainerRecord, actions: SwipeableAction[]) {
  record.count(actions.length)
  for (const { title, destructive, color } of actions) {
    const rgba = color === undefined ? undefined : nativeCssColor(color)
    record.string(title).flag(destructive).optionalNumber(rgba)
  }
}

export function Root({ children }: { children: ReactNode }) {
  const { edges, row } = readSwipeable(children, Actions, Action)
  const target = useRef<HTMLDivElement>(null)
  const latest = useRef(edges)
  const sent = useRef<{ node: number; bytes: Uint8Array }>(null)
  useLayoutEffect(() => {
    latest.current = edges
  })
  useLayoutEffect(() => {
    if (!(target.current instanceof PeachInstance)) return
    const { node } = target.current
    containerListeners.set(node, ({ event, payload: { edge, index } }) => {
      if (
        event === 'action' &&
        (edge === 'leading' || edge === 'trailing') &&
        typeof index === 'number' &&
        Number.isInteger(index)
      ) {
        latest.current[edge].actions[index]?.onAction()
      }
    })
    return () => {
      containerListeners.delete(node)
    }
  }, [])
  useLayoutEffect(() => {
    if (!(target.current instanceof PeachInstance)) return
    const { node } = target.current
    const record = new ContainerRecord(ContainerKind.androidSwipeRow)
      .flag(edges.leading.fullSwipe ?? true)
      .flag(edges.trailing.fullSwipe ?? true)
    writeActions(record, edges.leading.actions)
    writeActions(record, edges.trailing.actions)
    const bytes = record.bytes()
    if (sent.current?.node === node && sameRecord(bytes, sent.current.bytes)) return
    sent.current = { node, bytes }
    sendNativeContainer(node, 'androidSwipeRow', bytes)
  })
  return (
    <div {...rowLayout} ref={target}>
      {row}
    </div>
  )
}

export function Actions(_: SwipeableActionsProps) {
  return null
}

export function Action(_: SwipeableActionProps) {
  return null
}
