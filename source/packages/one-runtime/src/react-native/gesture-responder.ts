import { tagForInstance } from '@one/runtime/native/tags'
import {
  TouchPhase,
  GestureState,
  RecognizerKind,
  RecognizerFlag,
  Toggle,
  type PeachTouchEvent,
  type PeachNode,
  type RecognizerDesc,
} from '@one/runtime/web/coreContract'
import {
  commitHostMutation,
  PeachInstance,
  type BoxProps,
} from '@one/runtime/web/react-client'
import { useLayoutEffect, type RefObject } from 'react'
import type { CoreViewProps } from './View'

declare global {
  function __peachCall(
    op: 'gestureResponder',
    target: PeachNode,
    phase: number,
    invoke: (node: PeachNode, action: number, phase: number) => number,
  ): PeachNode
  function __peachCall(op: 'gestureCurrentResponder'): PeachNode
}

const handlers = new WeakMap<PeachInstance, ResponderProps>()
export type ResponderProps = Pick<
  CoreViewProps,
  | 'onStartShouldSetResponder'
  | 'onStartShouldSetResponderCapture'
  | 'onMoveShouldSetResponder'
  | 'onMoveShouldSetResponderCapture'
  | 'onResponderGrant'
  | 'onResponderReject'
  | 'onResponderMove'
  | 'onResponderRelease'
  | 'onResponderTerminate'
  | 'onResponderTerminationRequest'
> & {
  onResponderStart?(event: unknown): void
  onResponderEnd?(event: unknown): void
  onTouchStart?(event: unknown): void
  onTouchMove?(event: unknown): void
  onTouchEnd?(event: unknown): void
  onTouchCancel?(event: unknown): void
}
const responderProps = [
  'onStartShouldSetResponder',
  'onStartShouldSetResponderCapture',
  'onMoveShouldSetResponder',
  'onMoveShouldSetResponderCapture',
  'onResponderGrant',
  'onResponderReject',
  'onResponderMove',
  'onResponderRelease',
  'onResponderStart',
  'onResponderEnd',
  'onResponderTerminate',
  'onResponderTerminationRequest',
  'onTouchStart',
  'onTouchMove',
  'onTouchEnd',
  'onTouchCancel',
] as const
const responderRecognizer: RecognizerDesc = {
  kind: RecognizerKind.nativeView,
  flags: RecognizerFlag.staysWhenOutside | RecognizerFlag.yieldsToContinuous,
  cancelsTouchesInView: Toggle.off,
  delaysTouchesEnded: Toggle.off,
}
type Touch = {
  identifier: number
  locationX: number
  locationY: number
  pageX: number
  pageY: number
  timestamp: number
  target: number
}
type TouchRecord = {
  touchActive: boolean
  startPageX: number
  startPageY: number
  startTimeStamp: number
  currentPageX: number
  currentPageY: number
  currentTimeStamp: number
  previousPageX: number
  previousPageY: number
  previousTimeStamp: number
}
const contacts = new Map<number, { touch: Touch; target: PeachInstance }>()
const touchHistory = {
  touchBank: new Array<TouchRecord>(),
  numberActiveTouches: 0,
  indexOfSingleActiveTouch: -1,
  mostRecentTimeStamp: 0,
}

function dispatchTouch(target: PeachInstance, input: PeachTouchEvent) {
  const tag = tagForInstance(target)
  if (tag === null) return
  const touch: Touch = {
    identifier: input.pointer,
    locationX: input.x,
    locationY: input.y,
    pageX: input.surfaceX,
    pageY: input.surfaceY,
    timestamp: input.timeMs,
    target: tag,
  }
  const down = input.phase === TouchPhase.began
  const lifted = input.phase === TouchPhase.ended || input.phase === TouchPhase.cancelled
  const record = touchHistory.touchBank[input.pointer]
  touchHistory.touchBank[input.pointer] = {
    touchActive: !lifted,
    startPageX: down || !record ? touch.pageX : record.startPageX,
    startPageY: down || !record ? touch.pageY : record.startPageY,
    startTimeStamp: down || !record ? touch.timestamp : record.startTimeStamp,
    previousPageX: record?.currentPageX ?? touch.pageX,
    previousPageY: record?.currentPageY ?? touch.pageY,
    previousTimeStamp: record?.currentTimeStamp ?? touch.timestamp,
    currentPageX: touch.pageX,
    currentPageY: touch.pageY,
    currentTimeStamp: touch.timestamp,
  }
  if (lifted) contacts.delete(input.pointer)
  else contacts.set(input.pointer, { touch, target })
  touchHistory.numberActiveTouches = contacts.size
  touchHistory.indexOfSingleActiveTouch =
    contacts.size === 1 ? contacts.keys().next().value! : -1
  touchHistory.mostRecentTimeStamp = input.timeMs
  let stopped = false
  const event = {
    nativeEvent: {
      ...touch,
      touches: [...contacts.values()].map(({ touch }) => touch),
      changedTouches: [touch],
    },
    touchHistory,
    target: tag,
    currentTarget: tag,
    persist() {},
    preventDefault() {},
    stopPropagation() {
      stopped = true
    },
    isPropagationStopped: () => stopped,
  }
  const invoke = (node: PeachInstance, name: keyof ResponderProps) => {
    const callback: unknown = handlers.get(node)?.[name]
    return typeof callback === 'function'
      ? callback({
          ...event,
          currentTarget: tagForInstance(node) ?? tag,
          dispatchConfig: { registrationName: name },
        })
      : undefined
  }
  const nodes = target.container.nodes
  if (down || input.phase === TouchPhase.moved) {
    let blocker = 0
    const accepted = __peachCall(
      'gestureResponder',
      target.node,
      down ? 0 : 1,
      (handle, action, phase) => {
        const node = nodes.get(handle)
        if (!node) return 0
        const names = [
          phase ? 'onMoveShouldSetResponderCapture' : 'onStartShouldSetResponderCapture',
          phase ? 'onMoveShouldSetResponder' : 'onStartShouldSetResponder',
          'onResponderGrant',
          'onResponderTerminationRequest',
          'onResponderReject',
          'onResponderTerminate',
        ] as const
        const value = invoke(node, names[action]!)
        if (action === 2 && value === true) blocker = handle
        return (
          (value === true || (action === 3 && value === undefined) ? 1 : 0) |
          (stopped ? 2 : 0)
        )
      },
    )
    if (accepted && accepted === blocker) {
      const node = nodes.get(accepted)
      if (node?.recognizer)
        node.container.core.setRecognizerState(
          node.recognizer,
          GestureState.active,
          contacts.size,
        )
    }
  }
  const responder = nodes.get(__peachCall('gestureCurrentResponder'))
  if (responder) {
    if (down) invoke(responder, 'onResponderStart')
    else if (input.phase === TouchPhase.moved) invoke(responder, 'onResponderMove')
    else if (input.phase === TouchPhase.cancelled) {
      invoke(responder, 'onResponderTerminate')
      __peachCall('gestureClearResponder')
    } else {
      invoke(responder, 'onResponderEnd')
      if (
        ![...contacts.values()].some(({ target }) => {
          for (
            let at: PeachInstance | null = target;
            at;
            at = at.parent instanceof PeachInstance ? at.parent : null
          )
            if (at === responder) return true
          return false
        })
      ) {
        invoke(responder, 'onResponderRelease')
        __peachCall('gestureClearResponder')
      }
    }
  }
  const touchEventNames: Partial<Record<TouchPhase, keyof ResponderProps>> = {
    [TouchPhase.began]: 'onTouchStart',
    [TouchPhase.moved]: 'onTouchMove',
    [TouchPhase.ended]: 'onTouchEnd',
    [TouchPhase.cancelled]: 'onTouchCancel',
  }
  const name = touchEventNames[input.phase]
  if (name)
    for (
      let at: PeachInstance | null = target;
      at && !stopped;
      at = at.parent instanceof PeachInstance ? at.parent : null
    )
      invoke(at, name)
}

export function useNativeResponder(
  props: ResponderProps,
  instance: RefObject<PeachInstance | null>,
): Pick<BoxProps, 'onTouch' | 'recognizer'> {
  const observes = responderProps.some((name) => typeof props[name] === 'function')
  useLayoutEffect(() => {
    const node = instance.current
    if (!node || !observes) return
    handlers.set(node, props)
  }, [instance, props, observes])
  useLayoutEffect(() => {
    const node = instance.current
    if (!node || !observes) return
    const handle = node.node
    return () => {
      handlers.delete(node)
      for (const [pointer, contact] of contacts)
        if (contact.target === node) contacts.delete(pointer)
      commitHostMutation(node, (txn) => txn.clearResponder(handle))
    }
  }, [instance, observes])
  return observes
    ? {
        recognizer: responderRecognizer,
        onTouch: (event) => {
          if (instance.current) dispatchTouch(instance.current, event)
        },
      }
    : {}
}
