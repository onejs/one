// pointer, touch and compatibility mouse events from the core's touch stream,
// in Chromium's order for a touch screen. the core owns the stream: it picks
// the observing node and captures the touch to it. when a scroll takes the
// touch it cancels the touch under a native scroll view, and under a CSS
// scroller cancels only the pointer while the touch's events go on
// uncancelable. its hit test picks each event's element.

import {
  modifierKeys,
  TouchPhase,
  type PeachNode,
  type PeachRect,
  type PeachTouchEvent,
} from '../../web/coreContract'
import {
  MouseEvent,
  outermostTarget,
  PointerEvent,
  Touch,
  TouchEvent,
  type DOMPathNode,
  type Event,
} from '../../web/dom-events'

export const POINTER_EVENT_TYPES = [
  'pointerdown',
  'pointermove',
  'pointerup',
  'pointercancel',
  'pointerover',
  'pointerout',
  'pointerenter',
  'pointerleave',
  'gotpointercapture',
  'lostpointercapture',
  'touchstart',
  'touchmove',
  'touchend',
  'touchcancel',
] as const
// fired by a tap, so they need the tap recognizer rather than the touch stream
export const MOUSE_EVENT_TYPES = [
  'mousedown',
  'mouseup',
  'mousemove',
  'mouseover',
  'mouseout',
  'mouseenter',
  'mouseleave',
] as const
export const POINTER_TYPES: ReadonlySet<string> = new Set(POINTER_EVENT_TYPES)
export const MOUSE_TYPES: ReadonlySet<string> = new Set(MOUSE_EVENT_TYPES)

type Names = {
  pointerdown: 'PointerDown'
  pointermove: 'PointerMove'
  pointerup: 'PointerUp'
  pointercancel: 'PointerCancel'
  pointerover: 'PointerOver'
  pointerout: 'PointerOut'
  pointerenter: 'PointerEnter'
  pointerleave: 'PointerLeave'
  gotpointercapture: 'GotPointerCapture'
  lostpointercapture: 'LostPointerCapture'
  touchstart: 'TouchStart'
  touchmove: 'TouchMove'
  touchend: 'TouchEnd'
  touchcancel: 'TouchCancel'
  contextmenu: 'ContextMenu'
  mousedown: 'MouseDown'
  mouseup: 'MouseUp'
  mousemove: 'MouseMove'
  mouseover: 'MouseOver'
  mouseout: 'MouseOut'
  mouseenter: 'MouseEnter'
  mouseleave: 'MouseLeave'
}
type Handlers<E> = {
  [K in keyof Names as `on${Names[K]}` | `on${Names[K]}Capture`]?: (
    event: (K extends `touch${string}`
      ? TouchEvent
      : K extends `mouse${string}`
        ? MouseEvent
        : PointerEvent) &
      E,
  ) => void
}
export type PointerProps<Target> = Handlers<{
  target: Target
  currentTarget: Target | null
}>

export type PointerHost<Node extends DOMPathNode> = {
  hit(x: number, y: number, root?: PeachNode): Node | undefined
  element(node: PeachNode | undefined): Node | undefined
  // the popup `node` is in, when the host shows it above the page
  popup(node: Node): PeachNode | undefined
  rect(node: Node): PeachRect | undefined
  contains(ancestor: Node, node: Node): boolean
  parent(node: Node): Node | undefined
  // `hears` is whether any listener would run for a leave or enter sent to one of them
  crossing(
    from: Node | undefined,
    to: Node | undefined,
  ): { left: Node[]; entered: Node[]; hears(node: Node, type: string): boolean }
  dispatch(event: Event, target: Node, react?: boolean): void
  // React's own enter or leave: its handlers on `nodes`, the event at `target`
  dispatchReact(event: Event, target: Node, nodes: readonly Node[]): void
}

type Stream<Node> = {
  pointer: number
  observer: PeachNode
  // a mouse drag looks here, then in the page around it
  popup: PeachNode | undefined
  pointerId: number
  primary: boolean
  target: Node
  // the touchstart target, which every later touch event of this touch keeps
  touchTarget: Node
  capture: Node | undefined
  explicit: boolean
  // a setPointerCapture or release not yet announced with got or lost
  pendingCapture: Node | undefined | null
  x: number
  y: number
  timeMs: number
  // preventDefault on touchstart or touchmove cancels the tap's mouse events and click
  touchPrevented: boolean
  // a touchmove nobody prevented makes the touch a gesture, whose later
  // touchmoves and touchend Chromium sends uncancelable, scrolling or not
  gesture: boolean
  // preventDefault on pointerdown cancels the tap's mouse events
  downPrevented: boolean
  // a CSS scroller took the touch: its pointer is cancelled
  scrolled: boolean
}

const BUTTON_PRESSED = 1
// Chromium's touch tap count (ui GestureConfiguration): taps within 400 ms and
// 20 px of the last one count up to three, whatever element they land on
const REPEAT_TAP_MS = 400
const REPEAT_TAP_DISTANCE = 20
const MAX_TAP_COUNT = 3

export class DOMPointers<Node extends DOMPathNode> {
  private readonly streams = new Map<number, Stream<Node>>()
  private nextPointerId = 2
  private mouseTarget: Node | undefined
  private lastTap: { x: number; y: number; timeMs: number; count: number } | undefined
  // the click and mouse events of a tap, run once its touch has ended
  private readonly afterRelease: (() => void)[] = []
  private released: { touchPrevented: boolean; downPrevented: boolean } | undefined
  private hoverTarget: Node | undefined
  private modifiers = 0

  constructor(
    private readonly host: PointerHost<Node>,
    private readonly pointerType: 'mouse' | 'touch' = 'touch',
  ) {}

  // a mouse or trackpad moving with no button down over `target`, or off the
  // surface: the pointer's boundary events, then the mouse's, then
  // pointermove and mousemove
  hover(target: Node | undefined, x: number, y: number, timeMs: number, modifiers = 0) {
    this.modifiers = modifiers
    const pointer = (type: string, related?: Node) => {
      const boundary = type.endsWith('enter') || type.endsWith('leave')
      return new PointerEvent(type, {
        bubbles: !boundary,
        cancelable: !boundary,
        composed: !boundary,
        ...this.position(x, y),
        button: -1,
        buttons: 0,
        pointerId: 1,
        pointerType: 'mouse',
        isPrimary: true,
        width: 1,
        height: 1,
        pressure: 0,
        relatedTarget: related ?? null,
        detail: 0,
      })
    }
    const previous = this.hoverTarget
    if (previous !== target) {
      this.hoverTarget = target
      this.crossing('pointer', previous, target, pointer, timeMs)
    }
    const left = this.mouseTarget
    if (left !== target) {
      this.mouseTarget = target
      this.crossing(
        'mouse',
        left,
        target,
        (type, related) => this.mouseEvent(type, x, y, 0, related),
        timeMs,
      )
    }
    if (!target) return
    this.send(pointer('pointermove'), target, timeMs)
    this.send(this.mouseEvent('mousemove', x, y, 0), target, timeMs)
  }

  // a long press: Chromium moves the emulated mouse there, then sends
  // contextmenu while the finger is still down, and the release clicks nothing
  contextMenu(within: Node, x: number, y: number, timeMs: number) {
    const target = this.host.hit(x, y)
    if (!target || !this.host.contains(within, target)) return
    if (this.pointerType === 'touch') this.mouse(target, x, y, timeMs, false)
    this.emitContextMenu(target, x, y, timeMs, false)
  }

  emitContextMenu(
    target: Node,
    x: number,
    y: number,
    timeMs: number,
    secondary: boolean,
  ) {
    this.modifiers = 0
    const stream = this.streams.values().next().value
    const event = new PointerEvent('contextmenu', {
      bubbles: true,
      cancelable: true,
      composed: true,
      ...this.position(x, y),
      button: secondary ? 2 : -1,
      buttons: secondary ? 2 : 0,
      pointerId: stream?.pointerId ?? 1,
      pointerType: this.pointerType,
      isPrimary: true,
      detail: 0,
    })
    this.send(event, target, timeMs)
  }

  touch(event: PeachTouchEvent) {
    this.modifiers = event.modifiers ?? 0
    const { pointer, surfaceX: x, surfaceY: y, timeMs } = event
    const mouse = this.pointerType === 'mouse'
    if (event.phase === TouchPhase.began) {
      const target = mouse
        ? this.host.element(event.hit)
        : this.host.hit(x, y, event.node)
      if (!target) return
      const stream: Stream<Node> = {
        pointer,
        observer: event.node,
        popup: mouse ? this.host.popup(target) : undefined,
        pointerId: mouse ? 1 : this.nextPointerId++,
        primary: this.streams.size === 0,
        target,
        touchTarget: target,
        capture: mouse ? undefined : target,
        explicit: false,
        pendingCapture: undefined,
        x,
        y,
        timeMs,
        touchPrevented: false,
        gesture: false,
        downPrevented: false,
        scrolled: false,
      }
      this.streams.set(pointer, stream)
      this.released = undefined
      this.boundary(
        stream,
        mouse ? this.hoverTarget : undefined,
        target,
        mouse ? 0 : BUTTON_PRESSED,
      )
      stream.downPrevented = this.pointer(
        'pointerdown',
        stream,
        BUTTON_PRESSED,
        0,
      ).defaultPrevented
      if (mouse) {
        if (stream.downPrevented) return true
        const down = this.mouseEvent('mousedown', x, y, BUTTON_PRESSED)
        this.send(down, target, timeMs)
        return down.defaultPrevented
      } else stream.touchPrevented = this.touchEvent('touchstart', stream)
      return
    }
    const stream = this.streams.get(pointer)
    if (!stream) return
    stream.x = x
    stream.y = y
    stream.timeMs = timeMs
    if (event.phase === TouchPhase.scrolled) {
      stream.scrolled = true
      this.pointer('pointercancel', stream, 0, -1)
      this.release(stream)
      this.boundary(stream, stream.target, undefined)
      return
    }
    if (event.phase === TouchPhase.moved || event.phase === TouchPhase.movedInSlop) {
      if (!stream.scrolled) {
        this.retarget(stream, mouse ? undefined : event.node)
        this.pointer('pointermove', stream, BUTTON_PRESSED, -1)
        if (mouse && !stream.downPrevented)
          this.send(
            this.mouseEvent('mousemove', x, y, BUTTON_PRESSED),
            stream.target,
            timeMs,
          )
      }
      if (mouse || event.phase === TouchPhase.movedInSlop) return
      if (this.touchEvent('touchmove', stream)) stream.touchPrevented = true
      else if (!stream.touchPrevented) stream.gesture = true
      return
    }
    if (stream.scrolled) {
      this.streams.delete(pointer)
      if (!mouse)
        this.touchEvent(
          event.phase === TouchPhase.cancelled ? 'touchcancel' : 'touchend',
          stream,
        )
      this.afterRelease.length = 0
      return
    }
    const cancelled = event.phase === TouchPhase.cancelled
    this.retarget(stream, mouse ? undefined : event.node)
    this.pointer(cancelled ? 'pointercancel' : 'pointerup', stream, 0, cancelled ? -1 : 0)
    if (mouse && !cancelled && !stream.downPrevented)
      this.send(this.mouseEvent('mouseup', x, y, 0), stream.target, timeMs)
    this.release(stream)
    this.boundary(
      stream,
      stream.target,
      mouse && !cancelled ? this.under(stream) : undefined,
      0,
    )
    this.streams.delete(pointer)
    if (!mouse && this.touchEvent(cancelled ? 'touchcancel' : 'touchend', stream))
      stream.touchPrevented = true
    if (cancelled) {
      this.afterRelease.length = 0
      return
    }
    this.released = {
      touchPrevented: stream.touchPrevented,
      downPrevented: stream.downPrevented,
    }
    if (this.streams.size) return
    for (const run of this.afterRelease.splice(0)) run()
  }

  // whether the app cancelled the mousedown a touch's tap synthesizes, whose
  // default moves focus
  tapPrevented(pointer: number) {
    const stream = this.streams.get(pointer)
    return Boolean(stream && (stream.touchPrevented || stream.downPrevented))
  }

  // a tap's compatibility mouse events then its click, after the touch's own
  // events: the core reports the tap before the touch's end
  tap(
    target: Node,
    x: number,
    y: number,
    timeMs: number,
    click: (detail: number) => Node,
    modifiers = 0,
  ) {
    const run = () => {
      this.modifiers = modifiers
      const released = this.released
      this.released = undefined
      if (released?.touchPrevented) return
      if (this.pointerType === 'touch')
        this.mouse(target, x, y, timeMs, !released?.downPrevented)
      const last = this.lastTap
      const count =
        last &&
        last.count < MAX_TAP_COUNT &&
        timeMs - last.timeMs <= REPEAT_TAP_MS &&
        Math.hypot(x - last.x, y - last.y) <= REPEAT_TAP_DISTANCE
          ? last.count + 1
          : 1
      this.lastTap = { x, y, timeMs, count }
      const clicked = click(count)
      if (count !== 2) return
      const event = new MouseEvent('dblclick', {
        bubbles: true,
        cancelable: true,
        composed: true,
        ...this.position(x, y),
        detail: 2,
      })
      this.send(event, clicked, timeMs)
    }
    if (this.streams.size) this.afterRelease.push(run)
    else run()
  }

  setCapture(element: Node, pointerId: number) {
    const stream = this.byId(pointerId)
    if (!stream) throw new Error('NotFoundError: no active pointer with that id')
    stream.pendingCapture = element
  }

  releaseCapture(element: Node, pointerId: number) {
    const stream = this.byId(pointerId)
    if (!stream) throw new Error('NotFoundError: no active pointer with that id')
    const capture =
      stream.pendingCapture === undefined ? stream.capture : stream.pendingCapture
    if (capture === element) stream.pendingCapture = null
  }

  hasCapture(element: Node, pointerId: number) {
    const stream = this.byId(pointerId)
    if (!stream) return false
    const capture =
      stream.pendingCapture === undefined ? stream.capture : stream.pendingCapture
    return capture === element
  }

  removed(element: Node & { node: PeachNode }) {
    for (const stream of this.streams.values()) {
      // the core sends no further events once the observing node is gone.
      // removing only a hit child still leaves its observer in charge.
      if (stream.observer === element.node) {
        this.streams.delete(stream.pointer)
        this.afterRelease.length = 0
        continue
      }
      if (stream.capture && this.host.contains(element, stream.capture)) {
        stream.capture = undefined
        stream.pendingCapture = undefined
      }
      if (this.host.contains(element, stream.target))
        stream.target = this.host.parent(element) ?? stream.target
    }
    if (this.mouseTarget && this.host.contains(element, this.mouseTarget))
      this.mouseTarget = undefined
    if (this.hoverTarget && this.host.contains(element, this.hoverTarget))
      this.hoverTarget = undefined
  }

  private byId(pointerId: number) {
    for (const stream of this.streams.values())
      if (stream.pointerId === pointerId) return stream
  }

  private under({ x, y, popup }: Stream<Node>) {
    const inside = popup ? this.host.hit(x, y, popup) : undefined
    return inside ?? this.host.hit(x, y)
  }

  private retarget(stream: Stream<Node>, root?: PeachNode) {
    const pending = stream.pendingCapture
    if (pending !== undefined) {
      stream.pendingCapture = undefined
      const previous = stream.explicit ? stream.capture : undefined
      if (pending !== previous) {
        stream.capture = pending ?? undefined
        stream.explicit = !!pending
        if (previous)
          this.pointer('lostpointercapture', stream, BUTTON_PRESSED, -1, previous)
        if (pending)
          this.pointer('gotpointercapture', stream, BUTTON_PRESSED, -1, pending)
      }
    }
    const next =
      stream.capture ??
      (root === undefined
        ? this.under(stream)
        : this.host.hit(stream.x, stream.y, root)) ??
      stream.target
    if (next === stream.target) return
    const previous = stream.target
    stream.target = next
    this.boundary(stream, previous, next)
  }

  private release(stream: Stream<Node>) {
    const capture = stream.explicit ? stream.capture : undefined
    stream.capture = undefined
    stream.explicit = false
    stream.pendingCapture = undefined
    // the implicit touch capture ends without lostpointercapture
    if (capture) this.pointer('lostpointercapture', stream, 0, -1, capture)
  }

  private boundary(
    stream: Stream<Node>,
    from: Node | undefined,
    to: Node | undefined,
    buttons = to ? BUTTON_PRESSED : 0,
  ) {
    if (from === to) return
    this.crossing(
      'pointer',
      from,
      to,
      (type, related) => this.pointerEvent(type, stream, buttons, -1, related),
      stream.timeMs,
    )
    if (this.pointerType === 'mouse') {
      this.hoverTarget = this.mouseTarget = to
      this.crossing(
        'mouse',
        from,
        to,
        (type, related) => this.mouseEvent(type, stream.x, stream.y, buttons, related),
        stream.timeMs,
      )
    }
  }

  // out, leave, over and enter as the UI Events spec orders them. React makes
  // its own enter and leave from over, or from out when nothing is entered,
  // with the innermost element as their target.
  private crossing(
    kind: 'pointer' | 'mouse',
    from: Node | undefined,
    to: Node | undefined,
    make: (type: string, related: Node | undefined) => MouseEvent,
    timeMs: number,
  ) {
    if (from === to) return
    const { left, entered, hears } = this.host.crossing(from, to)
    const reactBoundary = () => {
      if (from && left.length) {
        const leave = make(`${kind}leave`, to)
        leave.relatedTarget = to ?? outermostTarget()
        this.prepare(leave, from, timeMs)
        this.host.dispatchReact(leave, from, left)
      }
      if (to && entered.length) {
        const enter = make(`${kind}enter`, from)
        enter.relatedTarget = from ?? outermostTarget()
        this.prepare(enter, to, timeMs)
        this.host.dispatchReact(enter, to, entered)
      }
    }
    // React makes its leave and enter from the out, and from the over only
    // when nothing was left
    if (from) {
      this.send(make(`${kind}out`, to), from, timeMs)
      reactBoundary()
      for (const node of left)
        if (hears(node, `${kind}leave`))
          this.send(make(`${kind}leave`, to), node, timeMs, false)
    }
    if (to) {
      this.send(make(`${kind}over`, from), to, timeMs)
      if (!from) reactBoundary()
      for (const node of entered)
        if (hears(node, `${kind}enter`))
          this.send(make(`${kind}enter`, from), node, timeMs, false)
    }
  }

  private pointer(
    type: string,
    stream: Stream<Node>,
    buttons: number,
    button: number,
    target = stream.target,
  ) {
    const event = this.pointerEvent(type, stream, buttons, button)
    this.send(event, target, stream.timeMs)
    return event
  }

  private pointerEvent(
    type: string,
    stream: Stream<Node>,
    buttons: number,
    button: number,
    relatedTarget?: Node,
  ) {
    const boundary = type.endsWith('enter') || type.endsWith('leave')
    return new PointerEvent(type, {
      bubbles: !boundary,
      cancelable: !boundary && !type.endsWith('capture') && type !== 'pointercancel',
      composed: !boundary,
      ...this.position(stream.x, stream.y),
      button,
      buttons,
      pointerId: stream.pointerId,
      pointerType: this.pointerType,
      isPrimary: stream.primary,
      width: 1,
      height: 1,
      pressure: buttons ? 0.5 : 0,
      relatedTarget: relatedTarget ?? null,
      detail: 0,
    })
  }

  private touchEvent(type: string, stream: Stream<Node>) {
    const touchOf = (each: Stream<Node>) =>
      new Touch({
        identifier: each.pointer,
        target: each.touchTarget,
        clientX: each.x,
        clientY: each.y,
        screenX: each.x,
        screenY: each.y,
        radiusX: 0.5,
        radiusY: 0.5,
        force: 1,
      })
    const ended = type === 'touchend' || type === 'touchcancel'
    const active = [...this.streams.values()].filter((each) => !ended || each !== stream)
    const touches = active.map(touchOf)
    const event = new TouchEvent(type, {
      bubbles: true,
      cancelable:
        type !== 'touchcancel' &&
        !stream.scrolled &&
        !((type === 'touchend' || type === 'touchmove') && stream.gesture),
      composed: true,
      touches,
      targetTouches: touches.filter((touch) => touch.target === stream.touchTarget),
      changedTouches: [touchOf(stream)],
    })
    this.send(event, stream.touchTarget, stream.timeMs)
    return event.defaultPrevented
  }

  private mouseEvent(
    type: string,
    x: number,
    y: number,
    buttons: number,
    related?: Node,
  ) {
    const boundary = type.endsWith('enter') || type.endsWith('leave')
    return new MouseEvent(type, {
      bubbles: !boundary,
      cancelable: !boundary,
      composed: !boundary,
      ...this.position(x, y),
      buttons,
      relatedTarget: related ?? null,
      detail: type === 'mousedown' || type === 'mouseup' ? 1 : 0,
    })
  }

  private mouse(target: Node, x: number, y: number, timeMs: number, press: boolean) {
    const make = (type: string, buttons: number, related?: Node) =>
      this.mouseEvent(type, x, y, buttons, related)
    const previous = this.mouseTarget
    if (previous !== target) {
      this.mouseTarget = target
      this.crossing(
        'mouse',
        previous,
        target,
        (type, related) => make(type, 0, related),
        timeMs,
      )
    }
    this.send(make('mousemove', 0), target, timeMs)
    if (!press) return
    this.send(make('mousedown', BUTTON_PRESSED), target, timeMs)
    this.send(make('mouseup', 0), target, timeMs)
  }

  private position(x: number, y: number) {
    const point = { clientX: x, clientY: y, screenX: x, screenY: y }
    return this.modifiers ? { ...point, ...modifierKeys(this.modifiers) } : point
  }

  private prepare(event: MouseEvent | TouchEvent, target: Node, timeMs: number) {
    event.isTrusted = true
    event.timeStamp = timeMs
    if (event instanceof MouseEvent) {
      const rect = this.host.rect(target)
      event.offsetX = event.clientX - (rect?.x ?? 0)
      event.offsetY = event.clientY - (rect?.y ?? 0)
    }
  }

  private send(
    event: MouseEvent | TouchEvent,
    target: Node,
    timeMs: number,
    react = true,
  ) {
    this.prepare(event, target, timeMs)
    this.host.dispatch(event, target, react)
  }
}
