/// <reference path="./web/assets.d.ts" />

import {
  FlingDirection,
  GestureState,
  RecognizerFlag,
  RecognizerKind,
} from './gesture/codes'
import { ArenaPhase, createGestureModule } from './gesture/gestureArena'
import { readArenaConfig } from './gesture/gestureConfig'
import { mountGestures } from './gesture/gestures'
import {
  ArenaWheelPhase,
  WheelGestureArena,
  createHorizontalWheelLock,
  domDescendantConsumesWheel,
  normalizeWheelDelta,
  normalizeWheelZoomDelta,
  planUsesWheel,
  readSafariGestureEvent,
  readWheelLikeEvent,
} from './gesture/wheelGestures'
import {
  createSlot,
  Gestures as gestureMethods,
  declarations,
  deliverSample,
  dispatchPointers,
  flatten,
  attachGesturePlan,
  useGesturePlan,
  type Gesture,
  type GesturePlan,
  type GestureScroll,
  type GestureSource,
  type GestureWheelEvent,
  type Pointer,
  type Slot,
} from './gesturePlan'
import { observeBounds, observedBounds } from './observedBounds'
import { Values } from './values.web'
import wasmUrl from './web/gestures.wasm?url'
import type { ArenaConfig, ArenaEvent, RecognizerDesc } from './gesture/gestureContract'

export type * from './gesturePlan'

type Host = HTMLElement | SVGElement
type PointerSource = Exclude<GestureSource, 'wheel'>
type Contact = {
  id: number
  x: number
  y: number
  path: number[]
  composedPath: readonly (EventTarget | undefined)[]
  source: PointerSource
  pointerId?: number
  touchId?: number
  timeStamp: number
}
type ScrollHold = {
  element: Element
  holdX: boolean
  x: number
  holdY: boolean
  y: number
  contactId: number
  clamping: boolean
  finishing: boolean
  finishRaf: number
  savedOverflowX?: string
  savedOverflowY?: string
}
type Binding = {
  element: Host
  config: ArenaConfig
  slot: Slot
  source?: PointerSource
  read: () => Gesture | undefined
}

const phases = ['down', 'move', 'up', 'cancel'] as const
let module: ReturnType<typeof createGestureModule> | undefined
const arenas = new WeakMap<Document, BrowserGestures>()

class BrowserGestures {
  users = 0
  private nextTag = 1
  private nextTouchContactId = 1_000_000
  private readonly bindings = new Map<number, Binding>()
  private readonly targets = new Map<Element, number[]>()
  private readonly contacts = new Map<number, Contact>()
  private readonly contactsByPointer = new Map<number, Contact>()
  private readonly contactsByTouch = new Map<number, Contact>()
  private readonly holds = new Map<Element, ScrollHold>()
  private holdListeners: AbortController | null = null
  private touchListeners: AbortController | null = null
  private simultaneousScrollUsers = 0
  private readonly events: ArenaEvent[] = []
  private readonly listeners = new AbortController()
  private readonly arena: WheelGestureArena
  private timer: ReturnType<typeof setTimeout> | undefined
  private readonly suppressed = new Set<number>()
  private readonly horizontalLock = createHorizontalWheelLock()
  private safariActiveTags: number[] | null = null
  private safariListeners: AbortController | null = null
  private readonly doc: Document

  constructor(document: Document, wasm: Awaited<ReturnType<typeof createGestureModule>>) {
    this.doc = document
    this.arena = new WheelGestureArena(
      wasm,
      (tag) => {
        const binding = this.bindings.get(tag)
        if (!binding) return null
        const rect = observedBounds(binding.element)
        if (!rect) return null
        const { left, top, width, height } = rect
        return { left, top, width, height, scroll: false }
      },
      (event) => this.events.push(event),
      () => 0,
    )
    const options = { capture: true, signal: this.listeners.signal }
    document.addEventListener(
      'pointerdown',
      (event) => this.pointer(ArenaPhase.down, event),
      options,
    )
    document.addEventListener(
      'pointermove',
      (event) => this.pointer(ArenaPhase.move, event),
      options,
    )
    document.addEventListener(
      'pointerup',
      (event) => this.pointer(ArenaPhase.up, event),
      options,
    )
    document.addEventListener(
      'pointercancel',
      (event) => this.pointer(ArenaPhase.cancel, event),
      options,
    )
    document.addEventListener(
      'lostpointercapture',
      (event) => this.pointer(ArenaPhase.cancel, event),
      options,
    )
    document.addEventListener(
      'pointerout',
      (event) => {
        if (!event.relatedTarget && !this.contactsByPointer.has(event.pointerId)) {
          this.arena.hover(
            event.pointerId,
            [],
            event.clientX,
            event.clientY,
            event.timeStamp,
          )
          this.publish()
        }
      },
      options,
    )
    document.defaultView?.addEventListener(
      'blur',
      (event) => {
        if (event.target !== event.currentTarget) return
        this.horizontalLock.clear()
        this.clearSafariListeners()
        this.arena.endWheel(false, performance.now())
        this.publish()
        for (const contact of [...this.contacts.values()]) {
          if (contact.pointerId !== undefined)
            this.contactsByPointer.delete(contact.pointerId)
          if (contact.touchId !== undefined) this.contactsByTouch.delete(contact.touchId)
          this.sample(ArenaPhase.cancel, contact, performance.now())
        }
        this.suppressed.clear()
        this.schedule()
      },
      options,
    )
    document.addEventListener(
      'click',
      (event) => {
        if (event.detail && this.suppressed.delete(event.pointerId)) {
          event.preventDefault()
          event.stopImmediatePropagation()
        }
      },
      options,
    )
    document.addEventListener(
      'contextmenu',
      (event) => {
        if (
          (event.pointerType !== 'mouse' || event.button !== 2) &&
          this.path(event).some((tag) => {
            const config = this.bindings.get(tag)?.config
            return (
              config?.kind === RecognizerKind.longPress &&
              config.enabled &&
              config.cancelsTouches
            )
          })
        )
          event.preventDefault()
      },
      options,
    )
  }

  mount(element: Host, plan: GesturePlan, current: () => Gesture[], slots: Slot[]) {
    const descriptors = new Map<number, RecognizerDesc>()
    mountGestures(
      {
        addRecognizer: (_, desc) => {
          const handle = this.nextTag++
          descriptors.set(handle, desc)
          return handle
        },
        setRecognizer: (handle, desc) => {
          descriptors.set(handle, desc)
        },
        removeRecognizer: (handle) => {
          descriptors.delete(handle)
        },
      },
      0,
      declarations(plan),
    )
    const bindings = [...descriptors].map(([handle, desc], index) => {
      const config = readArenaConfig(desc)
      config.groups = (desc.groups ?? []).map(({ kind, members }) => ({
        kind,
        members: members.map((branch) => branch.map(Number)),
      }))
      return [
        Number(handle),
        { element, config, slot: slots[index]!, read: () => current()[index] },
      ] as const
    })
    const ownTags = bindings.map(([tag]) => tag)
    const tags = this.targets.get(element) ?? []
    tags.push(...ownTags)
    this.targets.set(element, tags)
    const releaseBounds = observeBounds(element)
    const touchAction = element.style.touchAction
    const callout = element.style.getPropertyValue('-webkit-touch-callout')
    let blockX = false
    let blockY = false
    let blockPinch = false
    let hasSimultaneousScroll = false
    for (const [tag, binding] of bindings) {
      this.bindings.set(tag, binding)
      const config = binding.config
      this.arena.add(tag, config)
      if (!config.enabled) continue
      if (config.simultaneousWithScroll) hasSimultaneousScroll = true
      if (config.kind === RecognizerKind.pan && !config.simultaneousWithScroll) {
        const x = config.activeX.some(Number.isFinite)
        const y = config.activeY.some(Number.isFinite)
        blockX ||= x || !y
        blockY ||= y || !x
      }
      if (config.kind === RecognizerKind.fling && !config.simultaneousWithScroll) {
        const direction = Number.isFinite(config.direction)
          ? config.direction
          : FlingDirection.right
        blockX ||= !!(direction & (FlingDirection.left | FlingDirection.right))
        blockY ||= !!(direction & (FlingDirection.up | FlingDirection.down))
      }
      if (config.kind === RecognizerKind.longPress && config.cancelsTouches && !callout)
        element.style.setProperty('-webkit-touch-callout', 'none')
      if (config.kind === RecognizerKind.manual && !config.simultaneousWithScroll)
        blockX = blockY = true
      if (config.kind === RecognizerKind.pinch || config.kind === RecognizerKind.rotation)
        blockPinch = true
    }
    if (hasSimultaneousScroll) this.retainTouchListeners()
    const allowed = [!blockX && 'pan-x', !blockY && 'pan-y', !blockPinch && 'pinch-zoom']
      .filter(Boolean)
      .join(' ')
    if (
      (blockX || blockY || blockPinch) &&
      getComputedStyle(element).touchAction === 'auto'
    )
      element.style.touchAction = allowed || 'none'
    const assignedTouchAction = element.style.touchAction
    const wheelListeners = planUsesWheel(plan) ? new AbortController() : null
    if (wheelListeners) {
      element.addEventListener(
        'wheel',
        (event) => this.handleWheel(element, ownTags, event),
        { passive: false, signal: wheelListeners.signal },
      )
      element.addEventListener(
        'gesturestart',
        (event) => this.handleSafariStart(ownTags, event),
        { passive: false, signal: wheelListeners.signal },
      )
    }

    return () => {
      if (hasSimultaneousScroll) this.releaseTouchListeners()
      wheelListeners?.abort()
      if (this.safariActiveTags?.some((tag) => ownTags.includes(tag))) {
        this.clearSafariListeners()
        this.arena.endWheel(false, performance.now())
        this.publish()
      }
      for (const [tag] of bindings) {
        this.bindings.delete(tag)
        this.arena.remove(tag)
      }
      const remaining = (this.targets.get(element) ?? []).filter(
        (tag) => !ownTags.includes(tag),
      )
      if (remaining.length) this.targets.set(element, remaining)
      else this.targets.delete(element)
      releaseBounds?.()
      if (!callout && element.style.getPropertyValue('-webkit-touch-callout') === 'none')
        element.style.removeProperty('-webkit-touch-callout')
      if (element.style.touchAction === assignedTouchAction)
        element.style.touchAction = touchAction
      this.schedule()
    }
  }

  private path(event: Event | readonly (EventTarget | undefined)[]) {
    const parts = event instanceof Event ? event.composedPath() : event
    return parts.flatMap((part) =>
      part instanceof Element
        ? (this.targets.get(part) ?? []).filter(
            (tag) => this.bindings.get(tag)?.config.enabled,
          )
        : [],
    )
  }

  private hasSimultaneousScroll(path: readonly number[]) {
    return path.some((tag) => this.bindings.get(tag)?.config.simultaneousWithScroll)
  }

  private retainTouchListeners() {
    if (++this.simultaneousScrollUsers !== 1) return
    const next = new AbortController()
    this.touchListeners = next
    const passive = { capture: true, passive: true, signal: next.signal }
    this.doc.addEventListener('touchstart', (event) => this.touchStart(event), passive)
    this.doc.addEventListener('touchmove', (event) => this.touchMove(event), {
      capture: true,
      passive: false,
      signal: next.signal,
    })
    this.doc.addEventListener(
      'touchend',
      (event) => this.touchEnd(ArenaPhase.up, event),
      passive,
    )
    this.doc.addEventListener(
      'touchcancel',
      (event) => this.touchEnd(ArenaPhase.cancel, event),
      passive,
    )
  }

  private releaseTouchListeners() {
    if (this.simultaneousScrollUsers === 0) return
    if (--this.simultaneousScrollUsers !== 0) return
    this.touchListeners?.abort()
    this.touchListeners = null
  }

  private clearFinishingHolds(composedPath: readonly (EventTarget | undefined)[]) {
    for (const part of composedPath) {
      if (!(part instanceof Element)) continue
      const hold = this.holds.get(part)
      if (hold?.finishing) this.releaseHold(part)
    }
  }

  private touchStart(event: TouchEvent) {
    const composedPath = event.composedPath()
    this.clearFinishingHolds(composedPath)
    const path = this.path(composedPath)
    if (!this.hasSimultaneousScroll(path)) return
    for (let i = 0; i < event.changedTouches.length; i++) {
      const touch = event.changedTouches.item(i)
      if (!touch || this.contactsByTouch.has(touch.identifier)) continue
      const existing = [...this.contacts.values()].find(
        (item) =>
          item.source === 'touch' &&
          item.touchId === undefined &&
          Math.abs(item.x - touch.clientX) <= 2 &&
          Math.abs(item.y - touch.clientY) <= 2 &&
          Math.abs(item.timeStamp - event.timeStamp) <= 100,
      )
      if (existing) {
        existing.touchId = touch.identifier
        existing.composedPath = composedPath
        this.contactsByTouch.set(touch.identifier, existing)
        continue
      }
      const id = ++this.nextTouchContactId
      const contact: Contact = {
        id,
        x: touch.clientX,
        y: touch.clientY,
        path,
        composedPath,
        source: 'touch',
        touchId: touch.identifier,
        timeStamp: event.timeStamp,
      }
      this.contacts.set(id, contact)
      this.contactsByTouch.set(touch.identifier, contact)
      this.sample(ArenaPhase.down, contact, event.timeStamp)
    }
  }

  private touchMove(event: TouchEvent) {
    let heldTouch = false
    for (let i = 0; i < event.changedTouches.length; i++) {
      const touch = event.changedTouches.item(i)
      if (!touch) continue
      const contact = this.contactsByTouch.get(touch.identifier)
      if (!contact) continue
      contact.x = touch.clientX
      contact.y = touch.clientY
      this.sample(ArenaPhase.move, contact, event.timeStamp)
      for (const hold of this.holds.values()) {
        if (hold.contactId === contact.id) {
          heldTouch = true
          this.pinHold(hold)
        }
      }
    }
    if (heldTouch && event.cancelable) event.preventDefault()
  }

  private touchEnd(phase: ArenaPhase, event: TouchEvent) {
    for (let i = 0; i < event.changedTouches.length; i++) {
      const touch = event.changedTouches.item(i)
      if (!touch) continue
      const contact = this.contactsByTouch.get(touch.identifier)
      if (!contact) continue
      this.contactsByTouch.delete(touch.identifier)
      if (contact.pointerId !== undefined)
        this.contactsByPointer.delete(contact.pointerId)
      contact.x = touch.clientX
      contact.y = touch.clientY
      this.sample(phase, contact, event.timeStamp)
    }
  }

  private ensureHoldListeners() {
    if (this.holdListeners) return
    const next = new AbortController()
    this.holdListeners = next
    this.doc.addEventListener(
      'scroll',
      (event) => {
        const target =
          event.target instanceof Element
            ? event.target
            : event.target === this.doc
              ? this.doc.scrollingElement
              : null
        if (!target) return
        const hold = this.holds.get(target)
        if (hold) this.pinHold(hold)
      },
      { capture: true, signal: next.signal },
    )
    const blockEvent = (event: Event) => {
      for (const part of event.composedPath()) {
        if (!(part instanceof Element)) continue
        const hold = this.holds.get(part)
        if (!hold) continue
        if (event.cancelable) event.preventDefault()
        this.pinHold(hold)
        return
      }
    }
    this.doc.addEventListener('wheel', blockEvent, {
      capture: true,
      passive: false,
      signal: next.signal,
    })
    this.doc.addEventListener('touchmove', blockEvent, {
      capture: true,
      passive: false,
      signal: next.signal,
    })
  }

  private pinHold(hold: ScrollHold) {
    if (hold.clamping) return
    const el = hold.element
    const needX = hold.holdX && el.scrollLeft !== hold.x
    const needY = hold.holdY && el.scrollTop !== hold.y
    if (!needX && !needY) return
    hold.clamping = true
    try {
      el.scrollTo({
        left: hold.holdX ? hold.x : el.scrollLeft,
        top: hold.holdY ? hold.y : el.scrollTop,
        behavior: 'instant',
      })
    } finally {
      hold.clamping = false
    }
  }

  private restoreOverflow(hold: ScrollHold) {
    if (!(hold.element instanceof HTMLElement)) return
    if (hold.savedOverflowX !== undefined) {
      hold.element.style.overflowX = hold.savedOverflowX
      hold.savedOverflowX = undefined
    }
    if (hold.savedOverflowY !== undefined) {
      hold.element.style.overflowY = hold.savedOverflowY
      hold.savedOverflowY = undefined
    }
  }

  private applyHold(
    element: Element,
    contactId: number,
    holdX: boolean,
    x: number,
    holdY: boolean,
    y: number,
  ) {
    if (!holdX && !holdY) return
    const existing = this.holds.get(element)
    if (existing) {
      if (existing.finishRaf) cancelAnimationFrame(existing.finishRaf)
      this.restoreOverflow(existing)
    }
    const hold: ScrollHold = existing ?? {
      element,
      holdX,
      x,
      holdY,
      y,
      contactId,
      clamping: false,
      finishing: false,
      finishRaf: 0,
    }
    hold.holdX = holdX
    hold.x = x
    hold.holdY = holdY
    hold.y = y
    hold.contactId = contactId
    hold.finishing = false
    hold.finishRaf = 0
    this.holds.set(element, hold)
    this.ensureHoldListeners()
    this.pinHold(hold)
  }

  private releaseHold(element: Element) {
    const existing = this.holds.get(element)
    if (!existing) return
    if (existing.finishRaf) cancelAnimationFrame(existing.finishRaf)
    this.restoreOverflow(existing)
    this.holds.delete(element)
    if (this.holds.size === 0) {
      this.holdListeners?.abort()
      this.holdListeners = null
    }
  }

  private finishHoldsForContact(contactId: number) {
    const view = this.doc.defaultView
    for (const hold of [...this.holds.values()]) {
      if (hold.contactId !== contactId || hold.finishing) continue
      hold.finishing = true
      const el = hold.element
      const targetLeft = hold.holdX ? hold.x : el.scrollLeft
      const targetTop = hold.holdY ? hold.y : el.scrollTop
      hold.clamping = true
      try {
        el.scrollTo({ left: targetLeft, top: targetTop, behavior: 'instant' })
      } finally {
        hold.clamping = false
      }
      if (!view) {
        this.releaseHold(el)
        continue
      }
      // commit one frame with overflow hidden on the held axis so the browser's
      // compositor aborts any GestureFlingStart launched after touchend.
      if (el instanceof HTMLElement) {
        if (hold.holdX && hold.savedOverflowX === undefined) {
          hold.savedOverflowX = el.style.overflowX
          el.style.overflowX = 'hidden'
        }
        if (hold.holdY && hold.savedOverflowY === undefined) {
          hold.savedOverflowY = el.style.overflowY
          el.style.overflowY = 'hidden'
        }
      }
      hold.finishRaf = view.requestAnimationFrame(() => {
        if (this.holds.get(el) !== hold || !hold.finishing) return
        this.pinHold(hold)
        hold.finishRaf = view.requestAnimationFrame(() => {
          if (this.holds.get(el) !== hold || !hold.finishing) return
          hold.clamping = true
          try {
            this.restoreOverflow(hold)
            el.scrollTo({ left: targetLeft, top: targetTop, behavior: 'instant' })
          } finally {
            hold.clamping = false
          }
          hold.finishRaf = view.requestAnimationFrame(() => {
            hold.finishRaf = 0
            if (this.holds.get(el) !== hold || !hold.finishing) return
            this.pinHold(hold)
            this.releaseHold(el)
          })
        })
      })
    }
  }

  private findScrollable(
    host: Host,
    composedPath: readonly (EventTarget | undefined)[],
    axis: 'x' | 'y',
  ): Element | null {
    const view = this.doc.defaultView
    if (!view) return null
    let fallback: Element | null = null
    for (const part of composedPath) {
      if (!(part instanceof Element)) continue
      const style = view.getComputedStyle(part)
      const overflow = axis === 'x' ? style.overflowX : style.overflowY
      const scrollable =
        overflow === 'auto' || overflow === 'scroll' || overflow === 'overlay'
      if (scrollable) {
        const max =
          axis === 'x'
            ? part.scrollWidth - part.clientWidth
            : part.scrollHeight - part.clientHeight
        if (max > 1) return part
        if (!fallback) fallback = part
      }
      if (part === host) break
    }
    return fallback
  }

  private createScrollHandle(element: Element, contactId: number): GestureScroll {
    return {
      get offset() {
        return { x: element.scrollLeft, y: element.scrollTop }
      },
      hold: (offset) => {
        const holdX =
          offset === undefined || offset.x !== undefined || offset.y === undefined
        const holdY =
          offset === undefined || offset.y !== undefined || offset.x === undefined
        this.applyHold(
          element,
          contactId,
          holdX,
          offset?.x ?? element.scrollLeft,
          holdY,
          offset?.y ?? element.scrollTop,
        )
      },
      release: () => this.releaseHold(element),
    }
  }

  private clearSafariListeners() {
    this.safariListeners?.abort()
    this.safariListeners = null
    this.safariActiveTags = null
  }

  private handleWheel(element: Host, ownTags: readonly number[], rawEvent: Event) {
    if (rawEvent.defaultPrevented) return
    const event = readWheelLikeEvent(rawEvent)
    if (!event) return
    const enabledTags = ownTags.filter((tag) => this.bindings.get(tag)?.config.enabled)
    if (!enabledTags.length) return
    const now = performance.now()
    const pageHeight = this.doc.defaultView?.innerHeight || 800

    if (event.ctrlKey || event.metaKey) {
      const deltaY = normalizeWheelZoomDelta(event, pageHeight)
      const consumed = this.arena.wheel(
        enabledTags,
        ArenaWheelPhase.delta,
        event.clientX,
        event.clientY,
        0,
        deltaY,
        true,
        now,
      )
      if (consumed) {
        event.preventDefault()
        this.publish()
        this.schedule()
      }
      return
    }

    const panBinding = enabledTags
      .map((tag) => this.bindings.get(tag))
      .find(
        (binding) => binding?.config.kind === RecognizerKind.pan && binding.config.wheel,
      )
    if (!panBinding) return

    const raw = normalizeWheelDelta(event, pageHeight)
    if (raw.x === 0 && raw.y === 0) return

    if (
      !panBinding.config.simultaneousWithScroll &&
      domDescendantConsumesWheel(element, event.target, raw.x, raw.y)
    ) {
      this.arena.endWheel(true, now)
      this.publish()
      this.schedule()
      return
    }

    const wheelOpt = panBinding.read()?.wheel
    const options = typeof wheelOpt === 'object' ? wheelOpt : undefined
    const lockedHorizontal =
      !!options?.lockHorizontal &&
      this.horizontalLock.claim(raw.x, raw.y, event.clientX, event.clientY, now)
    const deltaX = raw.x
    const deltaY = lockedHorizontal ? 0 : raw.y
    const axisLock: 'x' | null = lockedHorizontal ? 'x' : null

    if (options?.shouldConsume) {
      const rect = observedBounds(element)
      if (!rect) return
      const wheelEvent: GestureWheelEvent = {
        x: event.clientX - rect.left,
        y: event.clientY - rect.top,
        windowX: event.clientX,
        windowY: event.clientY,
        deltaX,
        deltaY,
        axisLock,
        shiftKey: event.shiftKey,
        altKey: event.altKey,
        preventDefault: () => event.preventDefault(),
      }
      if (!options.shouldConsume(wheelEvent)) {
        this.arena.endWheel(true, now)
        this.publish()
        this.schedule()
        return
      }
    }

    const consumed = this.arena.wheel(
      enabledTags,
      ArenaWheelPhase.delta,
      event.clientX,
      event.clientY,
      deltaX,
      deltaY,
      false,
      now,
    )
    if (consumed) {
      if (!panBinding.config.simultaneousWithScroll) event.preventDefault()
      this.publish()
      this.schedule()
    }
  }

  private handleSafariStart(ownTags: readonly number[], event: Event) {
    if (event.defaultPrevented) return
    const data = readSafariGestureEvent(event)
    if (!data) return
    const enabledTags = ownTags.filter((tag) => this.bindings.get(tag)?.config.enabled)
    if (!enabledTags.length) return
    const consumed = this.arena.wheel(
      enabledTags,
      ArenaWheelPhase.pinchStart,
      data.clientX,
      data.clientY,
      data.scale,
      data.rotation,
      true,
      performance.now(),
    )
    if (!consumed) return
    event.preventDefault()
    this.clearSafariListeners()
    this.safariActiveTags = enabledTags
    const next = new AbortController()
    this.safariListeners = next
    this.doc.addEventListener(
      'gesturechange',
      (changeEvent) => {
        const change = readSafariGestureEvent(changeEvent)
        if (!change || !this.safariActiveTags) return
        if (
          this.arena.wheel(
            this.safariActiveTags,
            ArenaWheelPhase.pinchChange,
            change.clientX,
            change.clientY,
            change.scale,
            change.rotation,
            true,
            performance.now(),
          )
        ) {
          changeEvent.preventDefault()
          this.publish()
          this.schedule()
        }
      },
      { passive: false, signal: next.signal },
    )
    this.doc.addEventListener(
      'gestureend',
      (endEvent) => {
        const end = readSafariGestureEvent(endEvent)
        const tags = this.safariActiveTags
        this.clearSafariListeners()
        if (!tags) return
        this.arena.wheel(
          tags,
          ArenaWheelPhase.pinchEnd,
          end?.clientX ?? 0,
          end?.clientY ?? 0,
          end?.scale ?? 1,
          end?.rotation ?? 0,
          true,
          performance.now(),
        )
        endEvent.preventDefault()
        this.publish()
        this.schedule()
      },
      { passive: false, signal: next.signal },
    )
    this.publish()
    this.schedule()
  }

  private pointer(phase: ArenaPhase, event: PointerEvent) {
    const { pointerId: id, clientX: x, clientY: y, timeStamp } = event
    if (phase === ArenaPhase.down) this.horizontalLock.clear()
    else if (phase === ArenaPhase.move) this.horizontalLock.onPointerMove(x, y)
    let contact = this.contactsByPointer.get(id)
    if (contact && contact.touchId !== undefined) {
      if (phase === ArenaPhase.up || phase === ArenaPhase.cancel)
        this.contactsByPointer.delete(id)
      return
    }
    if (phase === ArenaPhase.down) {
      if (event.button !== 0 || contact) return
      if (event.pointerType === 'touch') {
        const linked = [...this.contacts.values()].find(
          (item) =>
            item.touchId !== undefined &&
            item.pointerId === undefined &&
            Math.abs(item.x - x) <= 2 &&
            Math.abs(item.y - y) <= 2 &&
            Math.abs(item.timeStamp - timeStamp) <= 100,
        )
        if (linked) {
          linked.pointerId = id
          this.contactsByPointer.set(id, linked)
          return
        }
      }
      this.suppressed.delete(id)
      const composedPath = event.composedPath()
      this.clearFinishingHolds(composedPath)
      const path = this.path(composedPath)
      if (!path.length) return
      const source: PointerSource = event.pointerType === 'touch' ? 'touch' : 'pointer'
      const created: Contact = {
        id,
        pointerId: id,
        x,
        y,
        path,
        composedPath,
        source,
        timeStamp,
      }
      contact = created
      this.contacts.set(id, created)
      this.contactsByPointer.set(id, created)
      const target = composedPath[0]
      if (
        event.isTrusted &&
        target instanceof Element &&
        !(source === 'touch' && this.hasSimultaneousScroll(path))
      )
        target.setPointerCapture(id)
    } else if (!contact) {
      if (phase === ArenaPhase.move && !event.buttons && event.pointerType !== 'touch') {
        this.arena.hover(id, this.path(event), x, y, timeStamp)
        this.publish()
      }
      return
    }
    if (!contact) return
    if (phase === ArenaPhase.up || phase === ArenaPhase.cancel)
      this.contactsByPointer.delete(id)
    contact.x = x
    contact.y = y
    this.sample(phase, contact, timeStamp)
  }

  private sample(phase: ArenaPhase, contact: Contact, time: number) {
    if (phase === ArenaPhase.up || phase === ArenaPhase.cancel)
      this.contacts.delete(contact.id)
    const touches = [...this.contacts.values()]
    this.arena.pointer(contact.path, phase, contact, touches, time)
    this.publish(contact)
    for (const tag of contact.path) {
      const binding = this.bindings.get(tag)
      const gesture = binding?.read()
      if (
        !binding?.config.enabled ||
        !gesture ||
        (!gesture.custom &&
          !gesture.handlers.onPointers &&
          !gesture.handlers.onPointersBeforeStart)
      )
        continue
      const rect = observedBounds(binding.element)
      if (!rect) continue
      const pointer = ({ id, x, y }: Contact): Pointer => ({
        id,
        x: x - rect.left,
        y: y - rect.top,
        windowX: x,
        windowY: y,
      })
      const pointers = touches.filter((touch) => touch.path.includes(tag)).map(pointer)
      const set = (state: GestureState, count: number) => {
        if (!this.bindings.has(tag)) return
        this.arena.setState(tag, state, count)
        this.publish(contact)
        this.schedule()
      }
      dispatchPointers(
        binding.slot,
        gesture,
        {
          phase: phases[phase],
          changed: [pointer(contact)],
          pointers,
        },
        (count) => ({
          activate: () => set(GestureState.active, count),
          fail: () => set(GestureState.failed, count),
          end: () => set(GestureState.ended, count),
          scroll: (axis) => {
            const scrollable = this.findScrollable(
              binding.element,
              contact.composedPath,
              axis,
            )
            return scrollable ? this.createScrollHandle(scrollable, contact.id) : null
          },
        }),
      )
    }
    if (phase === ArenaPhase.up || phase === ArenaPhase.cancel)
      this.finishHoldsForContact(contact.id)
    this.schedule()
  }

  private publish(contact?: Contact) {
    for (const event of this.events.splice(0)) {
      const binding = this.bindings.get(event.tag)
      const gesture = binding?.read()
      if (!binding || !gesture) continue
      if (
        binding.config.cancelsTouches &&
        event.state === GestureState.active &&
        event.old !== GestureState.active &&
        binding.config.kind !== RecognizerKind.tap &&
        binding.config.kind !== RecognizerKind.hover &&
        binding.config.kind !== RecognizerKind.nativeView
      ) {
        for (const touch of this.contacts.values())
          if (touch.path.includes(event.tag)) this.suppressed.add(touch.id)
        if (contact?.path.includes(event.tag)) this.suppressed.add(contact.id)
      }
      let source: GestureSource
      if (event.wheel) {
        source = 'wheel'
      } else if (binding.config.kind === RecognizerKind.hover) {
        source = 'pointer'
      } else if (contact?.path.includes(event.tag)) {
        binding.source = contact.source
        source = contact.source
      } else {
        source = binding.source ?? 'pointer'
      }
      const sample = {
        ...event,
        oldState: event.old,
        surfaceX: event.absX,
        surfaceY: event.absY,
        durationMs: event.duration,
        source,
      }
      deliverSample(gesture, binding.slot, sample, Values.batch)
    }
  }

  private schedule() {
    clearTimeout(this.timer)
    const deadline = this.arena.nextDeadline()
    if (Number.isFinite(deadline)) {
      this.timer = setTimeout(
        () => {
          this.arena.advance(performance.now())
          this.publish()
          this.schedule()
        },
        Math.min(2_147_483_647, Math.max(0, deadline - performance.now())),
      )
    }
  }

  destroy() {
    this.clearSafariListeners()
    this.touchListeners?.abort()
    this.touchListeners = null
    this.holdListeners?.abort()
    this.holdListeners = null
    for (const hold of this.holds.values()) {
      if (hold.finishRaf) cancelAnimationFrame(hold.finishRaf)
      this.restoreOverflow(hold)
    }
    this.holds.clear()
    this.listeners.abort()
    clearTimeout(this.timer)
    this.arena.destroy()
  }
}

function mount(target: unknown, plan: GesturePlan, current: () => Gesture[]) {
  if (!(target instanceof HTMLElement || target instanceof SVGElement))
    throw new Error('useGesture requires a mounted One element')
  const gestures = flatten(plan)
  if (
    gestures.every(
      ({ declaration }) => (declaration.descriptor.flags ?? 0) & RecognizerFlag.disabled,
    )
  )
    return () => {}
  const slots = gestures.map(createSlot)
  const document = target.ownerDocument
  if (!module) {
    module = fetch(wasmUrl)
      .then((response) => {
        if (!response.ok)
          throw new Error(`Could not load One gesture core: ${response.status}`)
        return response.arrayBuffer()
      })
      .then((bytes) => createGestureModule(bytes))
  }
  let cancelled = false
  let release: (() => void) | undefined
  void module.then((wasm) => {
    if (cancelled) return
    let arena = arenas.get(document)
    if (!arena) {
      arena = new BrowserGestures(document, wasm)
      arenas.set(document, arena)
    }
    const unmount = arena.mount(target, plan, current, slots)
    arena.users++
    release = () => {
      unmount()
      if (--arena.users === 0) {
        arena.destroy()
        arenas.delete(document)
      }
    }
  })
  return () => {
    cancelled = true
    release?.()
  }
}

type WebGestures = Readonly<typeof gestureMethods>
export const Gestures: WebGestures = Object.freeze({ ...gestureMethods })

export function useGesture(plan?: GesturePlan) {
  return useGesturePlan(plan, mount)
}

// attaches a plan to an element without React; update and dispose follow the element's lifetime
export function attachGesture(element: Element, plan: GesturePlan) {
  return attachGesturePlan(mount, element, plan)
}
