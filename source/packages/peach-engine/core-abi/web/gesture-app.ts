import { style, styleRecord, type StyleEntry } from '@one/runtime/web/client'
import {
  EventType,
  FlingDirection,
  GestureState,
  NODE_NONE,
  NodeKind,
  Personality,
  type PeachCore,
  type PeachSurface,
} from '@one/runtime/web/coreContract'
import {
  gesture,
  mountGestures,
  type GesturePlan,
} from '../../../one-v3/src/platform/gesture/gestures'

// gesture recognizers and their relations on one screen, for the light web
// proof to drive with the same pointer sequences on every tier: a tap that
// requires a long press to fail, a single tap that requires a double tap to
// fail, and a child tap blocked by its parent's long press, which recognizes
// alongside a second long press; below them three pans: a default one, one
// whose vertical fail offset a vertical drag crosses before its horizontal
// active offset, and one over a vertical scroll view it yields a vertical
// drag to; then a pinch, a rotation and a long press that needs two touches;
// then a fling right, one left or down and one that needs two pointers; last
// a manual recognizer, a pan that activates only as the app sets its state
// and a hover
export const GESTURE_APP_WIDTH = 320
export const GESTURE_APP_HEIGHT = 768
// each box's left edge, 96 points square at top 12 for the first row, top 120
// for the pans, top 228 for the two-touch row, top 336 for the flings and top
// 444 for the manual row; the third holds a 48 point child at its center
export const GESTURE_BOXES = [8, 112, 216]
export const GESTURE_PAN_TOP = 120
export const GESTURE_TWO_TOP = 228
export const GESTURE_FLING_TOP = 336
export const GESTURE_MANUAL_TOP = 444
export const GESTURE_NATIVE_TOP = 552
export const GESTURE_YIELD_TOP = 660

export type GestureApp = {
  surface: PeachSurface
  tick(timeMs: number): void
  // the gesture events since the last read, thirteen numbers each: the
  // recognizer's index in the app, state, old state, pointers, the rounded
  // local point, translation and focal point, and the scale and rotation in
  // thousandths, then pointerInside
  state(): number[]
  // the app setting the state of the recognizer at that index
  setState(index: number, state: GestureState, pointers?: number): void
}

export function createGestureApp(core: PeachCore): GestureApp {
  const surface = core.createSurface({
    personality: Personality.none,
    width: GESTURE_APP_WIDTH,
    height: GESTURE_APP_HEIGHT,
    scale: 2,
    safeTop: 0,
    safeRight: 0,
    safeBottom: 0,
    safeLeft: 0,
    cornerRadii: [0, 0, 0, 0],
    dark: false,
  })
  const txn = core.begin(surface)
  const set = (node: number, entries: StyleEntry[]) =>
    txn.setStyle(node, styleRecord(entries))
  const screen = txn.create(NodeKind.box)
  core.setRoot(surface, screen)
  set(screen, [
    style.point('width', GESTURE_APP_WIDTH),
    style.point('height', GESTURE_APP_HEIGHT),
    style.rgb('backgroundColor', 0xffffff),
  ])
  const box = (parent: number, left: number, top: number, size: number, fill: number) => {
    const node = txn.create(NodeKind.box)
    set(node, [
      style.ordinal('position', 'absolute'),
      style.point('left', left),
      style.point('top', top),
      style.point('width', size),
      style.point('height', size),
      style.rgb('backgroundColor', fill),
    ])
    txn.insert(parent, node, NODE_NONE)
    return node
  }
  const [first, second, third] = GESTURE_BOXES.map((left) =>
    box(screen, left, 12, 96, 0xdddddd),
  )
  const child = box(third!, 24, 24, 48, 0x999999)
  const recognizers: number[] = []
  const add = (node: number, plan: GesturePlan) => {
    const binding = mountGestures(txn, node, plan)
    recognizers.push(...binding.handles)
    return binding.handles[0]!
  }
  add(first!, gesture.exclusive(gesture.longPress(), gesture.tap()))
  add(second!, gesture.exclusive(gesture.tap({ taps: 2 }), gesture.tap()))
  const childTap = add(child, gesture.tap())
  const parent = add(third!, gesture.longPress({ blocks: [childTap] }))
  add(third!, gesture.longPress({ simultaneousWith: [parent] }))
  const [panBox, offsetBox, scrollBox] = GESTURE_BOXES.map((left) =>
    box(screen, left, GESTURE_PAN_TOP, 96, 0xdddddd),
  )
  add(panBox!, gesture.pan())
  add(
    offsetBox!,
    gesture.pan({
      activeOffsetX: [-20, 20],
      failOffsetY: [-5, 5],
    }),
  )
  add(scrollBox!, gesture.pan())
  const [pinchBox, rotationBox, pressBox] = GESTURE_BOXES.map((left) =>
    box(screen, left, GESTURE_TWO_TOP, 96, 0xdddddd),
  )
  add(pinchBox!, gesture.pinch())
  add(rotationBox!, gesture.rotation())
  add(pressBox!, gesture.longPress({ pointers: 2 }))
  const [rightBox, leftDownBox, twoBox] = GESTURE_BOXES.map((left) =>
    box(screen, left, GESTURE_FLING_TOP, 96, 0xdddddd),
  )
  add(rightBox!, gesture.fling())
  add(
    leftDownBox!,
    gesture.fling({ direction: FlingDirection.left | FlingDirection.down }),
  )
  add(twoBox!, gesture.fling({ pointers: 2 }))
  const [manualBox, manualPanBox, hoverBox] = GESTURE_BOXES.map((left) =>
    box(screen, left, GESTURE_MANUAL_TOP, 96, 0xdddddd),
  )
  add(manualBox!, gesture.manual())
  add(manualPanBox!, gesture.pan({ manualActivation: true }))
  add(hoverBox!, gesture.hover())
  const [controlBox, cancellingBox, lockedBox] = GESTURE_BOXES.map((left) =>
    box(screen, left, GESTURE_NATIVE_TOP, 96, 0xdddddd),
  )
  add(controlBox!, gesture.nativeView({ uiControl: true }))
  add(controlBox!, gesture.tap({ cancelsTouchesInView: false }))
  add(cancellingBox!, gesture.nativeView({ uiControl: true, cancelsWhenOutside: true }))
  add(cancellingBox!, gesture.tap())
  add(lockedBox!, gesture.nativeView({ uiControl: true, disallowInterruption: true }))
  add(lockedBox!, gesture.pan())
  const yieldingBox = box(screen, GESTURE_BOXES[0]!, GESTURE_YIELD_TOP, 96, 0xdddddd)
  add(
    yieldingBox,
    gesture.nativeView({
      uiControl: true,
      disallowInterruption: true,
      yieldsToContinuous: true,
    }),
  )
  add(yieldingBox, gesture.pan())
  const scroll = txn.create(NodeKind.scroll)
  set(scroll, [style.point('width', 96), style.point('height', 96)])
  txn.insert(scrollBox!, scroll, NODE_NONE)
  // content taller than the view, so it consumes a vertical drag bounce or not
  const content = txn.create(NodeKind.box)
  set(content, [style.point('width', 96), style.point('height', 300)])
  txn.insert(scroll, content, NODE_NONE)
  txn.commit()
  let events: number[] = []
  return {
    surface,
    tick(timeMs) {
      for (const event of core.drainEvents())
        if (event.type === EventType.gesture)
          events.push(
            recognizers.indexOf(event.recognizer),
            event.state,
            event.oldState,
            event.pointers,
            Math.round(event.x),
            Math.round(event.y),
            Math.round(event.translationX),
            Math.round(event.translationY),
            Math.round(event.focalX),
            Math.round(event.focalY),
            Math.round(event.scale * 1000),
            Math.round(event.rotation * 1000),
            event.pointerInside ? 1 : 0,
          )
      core.frame(surface, timeMs)
    },
    state() {
      const read = events
      events = []
      return read
    },
    setState(index, state, pointers) {
      core.setRecognizerState(recognizers[index]!, state, pointers)
    },
  }
}
