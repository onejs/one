import type {
  FlingOptions,
  Gesture,
  GestureGroup,
  GestureOptions,
  GesturePlan,
  LongPressOptions,
  NativeViewOptions,
  PanOptions,
  TapOptions,
  TwoTouchOptions,
} from './gestureTypes'
export type { Gesture, GestureGroup, GestureOptions, GesturePlan } from './gestureTypes'
import {
  CompositionKind,
  gestureEventType,
  FlingField,
  LongPressField,
  PanField,
  RecognizerFlag,
  RecognizerKind,
  TapField,
  Toggle,
} from './codes'
import type {
  FlingConfig,
  LongPressConfig,
  PanConfig,
  TapConfig,
  PeachGestureEvent,
  PeachRecognizer,
  RecognizerDesc,
  RecognizerGroup,
} from './gestureContract'

type GestureTransaction = {
  addRecognizer(node: number, descriptor: RecognizerDesc): PeachRecognizer
  setRecognizer(handle: PeachRecognizer, descriptor: RecognizerDesc): void
  removeRecognizer(handle: PeachRecognizer): void
}

export type GestureBinding = {
  readonly handles: readonly PeachRecognizer[]
  resolveHandles(resolve: (handle: PeachRecognizer) => PeachRecognizer): void
  dispatch(event: PeachGestureEvent | { type: number }): boolean
  update(
    txn: GestureTransaction,
    configure: (handle: PeachRecognizer, descriptor: RecognizerDesc) => RecognizerDesc,
  ): void
  remove(txn: GestureTransaction): void
}

function fields<T extends object>(values: Partial<T>, masks: Record<keyof T, number>) {
  const config: Partial<T> = {}
  let set = 0
  for (const key in masks) {
    const value = values[key]
    if (value !== undefined) {
      config[key] = value
      set |= masks[key]
    }
  }
  return { ...config, set }
}

function recognize(
  kind: RecognizerKind,
  options: GestureOptions,
  config: Partial<RecognizerDesc> = {},
): Gesture {
  const toggle = (value: boolean | undefined) =>
    value === undefined ? Toggle.default : value ? Toggle.on : Toggle.off
  const hitSlop = options.hitSlop
  return {
    kind: 'recognizer',
    onEvent: options.onEvent,
    descriptor: {
      kind,
      ...config,
      flags:
        (config.flags ?? 0) |
        (options.enabled === false ? RecognizerFlag.disabled : 0) |
        (options.cancelsWhenOutside ? RecognizerFlag.cancelsWhenOutside : 0) |
        (hitSlop ? RecognizerFlag.hitSlop : 0),
      hitSlop: hitSlop && {
        left: hitSlop.left ?? NaN,
        top: hitSlop.top ?? NaN,
        right: hitSlop.right ?? NaN,
        bottom: hitSlop.bottom ?? NaN,
        width: hitSlop.width ?? NaN,
        height: hitSlop.height ?? NaN,
      },
      cancelsTouchesInView: toggle(options.cancelsTouchesInView),
      delaysTouchesBegan: toggle(options.delaysTouchesBegan),
      delaysTouchesEnded: toggle(options.delaysTouchesEnded),
      requireToFail: options.requireToFail,
      simultaneousWith: options.simultaneousWith,
      blocks: options.blocks,
    },
  }
}

export const gesture = {
  tap(options: TapOptions = {}): Gesture {
    return recognize(RecognizerKind.tap, options, {
      tap: fields<Omit<TapConfig, 'set'>>(options, TapField),
    })
  },
  longPress(options: LongPressOptions = {}): Gesture {
    return recognize(RecognizerKind.longPress, options, {
      longPress: fields<Omit<LongPressConfig, 'set'>>(options, LongPressField),
    })
  },
  pan(options: PanOptions = {}): Gesture {
    return recognize(RecognizerKind.pan, options, {
      pan: fields<Omit<PanConfig, 'set'>>(options, PanField),
      flags:
        (options.averageTouches ? RecognizerFlag.avgTouches : 0) |
        (options.manualActivation ? RecognizerFlag.manualActivation : 0),
    })
  },
  pinch(options: TwoTouchOptions = {}): Gesture {
    return recognize(RecognizerKind.pinch, options, {
      flags: options.manualActivation ? RecognizerFlag.manualActivation : 0,
    })
  },
  rotation(options: TwoTouchOptions = {}): Gesture {
    return recognize(RecognizerKind.rotation, options, {
      flags: options.manualActivation ? RecognizerFlag.manualActivation : 0,
    })
  },
  fling(options: FlingOptions = {}): Gesture {
    return recognize(RecognizerKind.fling, options, {
      fling: fields<Omit<FlingConfig, 'set'>>(options, FlingField),
    })
  },
  manual(options: GestureOptions = {}): Gesture {
    return recognize(RecognizerKind.manual, options)
  },
  hover(options: GestureOptions = {}): Gesture {
    return recognize(RecognizerKind.hover, options)
  },
  nativeView(options: NativeViewOptions = {}): Gesture {
    return recognize(RecognizerKind.nativeView, options, {
      flags:
        (options.activateOnStart ? RecognizerFlag.activateOnStart : 0) |
        (options.staysWhenOutside ? RecognizerFlag.staysWhenOutside : 0) |
        (options.uiControl ? RecognizerFlag.uiControl : 0) |
        (options.disallowInterruption ? RecognizerFlag.disallowInterruption : 0) |
        (options.yieldsToContinuous ? RecognizerFlag.yieldsToContinuous : 0),
    })
  },
  simultaneous(...members: [GesturePlan, ...GesturePlan[]]): GestureGroup {
    return { kind: 'simultaneous', members }
  },
  exclusive(...members: [GesturePlan, ...GesturePlan[]]): GestureGroup {
    return { kind: 'exclusive', members }
  },
  race(...members: [GesturePlan, ...GesturePlan[]]): GestureGroup {
    return { kind: 'race', members }
  },
}

// declarations carry composition branches; the core decides their relationships.
export function mountGestures(
  txn: GestureTransaction,
  node: number,
  plan: GesturePlan,
): GestureBinding {
  const declarations: Gesture[] = []
  const compositions: { kind: CompositionKind; members: Gesture[][] }[] = []
  const visit = (item: GesturePlan): Gesture[] => {
    if (item.kind === 'recognizer') {
      if (declarations.includes(item))
        throw new Error('a gesture declaration occurs twice in one composition')
      declarations.push(item)
      return [item]
    }
    const groups = item.members.map(visit)
    compositions.push({ kind: CompositionKind[item.kind], members: groups })
    return groups.flat()
  }
  visit(plan)
  const handles = new Map<Gesture, PeachRecognizer>()
  for (const item of declarations)
    handles.set(item, txn.addRecognizer(node, item.descriptor))
  const owner = declarations[0]!
  const descriptors = new Map(
    declarations.map((item) => [handles.get(item)!, item.descriptor]),
  )
  if (compositions.length) {
    const groups: RecognizerGroup[] = compositions.map((composition) => ({
      kind: composition.kind,
      members: composition.members.map((branch) =>
        branch.map((item) => handles.get(item)!),
      ),
    }))
    const descriptor = {
      ...owner.descriptor,
      groups,
    }
    descriptors.set(handles.get(owner)!, descriptor)
    txn.setRecognizer(handles.get(owner)!, descriptor)
  }
  const listeners = new Map(
    declarations.map((item) => [handles.get(item)!, item.onEvent]),
  )
  let mountedHandles = [...handles.values()]
  return {
    get handles() {
      return mountedHandles
    },
    resolveHandles(resolve) {
      mountedHandles = mountedHandles.map(resolve)
      for (const [handle, descriptor] of [...descriptors]) {
        const resolved = resolve(handle)
        const groups = descriptor.groups?.map((group) => ({
          kind: group.kind,
          members: group.members.map((branch) => branch.map(resolve)),
        }))
        descriptors.delete(handle)
        descriptors.set(resolved, groups ? { ...descriptor, groups } : descriptor)
        const listener = listeners.get(handle)
        listeners.delete(handle)
        listeners.set(resolved, listener)
      }
    },
    update(transaction, configure) {
      for (const [handle, descriptor] of descriptors)
        transaction.setRecognizer(handle, configure(handle, descriptor))
    },
    dispatch(event) {
      if (
        event.type !== gestureEventType ||
        !('recognizer' in event) ||
        !listeners.has(event.recognizer)
      )
        return false
      listeners.get(event.recognizer)?.(event)
      return true
    },
    remove(transaction) {
      for (const handle of mountedHandles) transaction.removeRecognizer(handle)
    },
  }
}
