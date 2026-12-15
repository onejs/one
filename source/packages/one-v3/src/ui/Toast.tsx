import {
  createContext,
  use,
  useCallback,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  useSyncExternalStore,
  type KeyboardEvent,
  type PointerEvent,
  type RefObject,
} from 'react'
import { createPortal } from 'react-dom'
import { observeBounds, observedBounds } from '../platform/observedBounds'
import { style } from '../style'
import { renderPart, stateAttributes, useMergedRefs, type PartProps } from './parts'
import { useFlag } from './primitives/flag'
import { focusVisible, trackInputModality } from './primitives/inputModality'
import { showPopoverSafely } from './primitives/popover'
import { animationsFinished } from './primitives/transitions'
import { RootContext, type RootContextValue } from './toastContent'
import { ToastStack, VIEWPORT_WIDTH, viewportOffsets } from './toastList'
import { ToastStore } from './toastStore'
import {
  TOAST_LIMIT,
  TOAST_TIMEOUT,
  type ToastListProps,
  type ToastObject,
  type ToastPosition,
  type ToastProviderProps,
  type ToastRootState,
  type ToastSwipeDirection,
  type ToastViewportProps,
  type UseToastManager,
} from './toastTypes'
import type { CSSProperties } from '../jsx'

// web: Base UI's toast. the Viewport is a polite live region in the top layer, a
// popover="manual" element raised above any popup opened before the newest
// toast; F6 moves focus to it, and hovering or focusing it expands the stack and
// holds every timer. each Root measures its height into the CSS variables the
// app stacks with, swipes away in its allowed directions, and leaves once its
// exit transition has finished. unless unstyled the Viewport is fixed at the
// Provider's position past the safe area, and List draws the default cards.

// a popover's ::backdrop covers the screen in the top layer though it draws
// nothing. Safari finds the color for the screen behind its bars by hit testing
// the page's edges for a fixed header, footer or sheet, and a region that is
// always open would put this backdrop in front of every one of them
const TOAST_CSS = '[data-one-ui-toasts]::backdrop{display:none}'

// keyboard focus, not a click, expands the stack
trackInputModality()

export { Action, Close, Content, Description, Title } from './toastContent'
export { createToastManager } from './toastStore'
export type {
  ToastAddOptions,
  ToastCloseReason,
  ToastContentState,
  ToastListProps,
  ToastPartState,
  ToastPosition,
  ToastProviderProps,
  ToastRootState,
  ToastViewportProps,
  ToastViewportState,
  ToastManager,
  ToastObject,
  ToastPromiseOptions,
  ToastSwipeDirection,
  ToastUpdateOptions,
  UseToastManager,
} from './toastTypes'

type ProviderValue = {
  store: ToastStore
  position: ToastPosition
  closeButton: boolean
  // each toast's root, for moving focus when one closes
  elements: Map<string, HTMLElement>
  // where F6 came from, for returning there
  previousFocus: { current: HTMLElement | null }
}

const ProviderContext = createContext<ProviderValue | null>(null)

function useProvider(part: string) {
  const provider = use(ProviderContext)
  if (!provider) throw new Error(`Toast.${part} must be inside Toast.Provider`)
  return provider
}

function useStoreState<T>(store: ToastStore, select: (store: ToastStore) => T) {
  const read = () => select(store)
  return useSyncExternalStore(store.subscribe, read, read)
}

export function Provider({
  timeout = TOAST_TIMEOUT,
  limit = TOAST_LIMIT,
  toastManager,
  position = 'bottom-right',
  closeButton = true,
  children,
}: ToastProviderProps) {
  const [shared] = useState<Omit<ProviderValue, 'position' | 'closeButton'>>(() => ({
    store: new ToastStore(timeout, limit),
    elements: new Map(),
    previousFocus: { current: null },
  }))
  const { store } = shared
  const value = useMemo<ProviderValue>(
    () => ({ ...shared, position, closeButton }),
    [shared, position, closeButton],
  )
  useLayoutEffect(() => store.configure(timeout, limit), [store, timeout, limit])
  useEffect(() => () => store.dispose(), [store])
  useEffect(
    () => (toastManager ? store.follow(toastManager) : undefined),
    [store, toastManager],
  )
  return <ProviderContext value={value}>{children}</ProviderContext>
}

export function useToastManager(): UseToastManager {
  const { store } = useProvider('useToastManager')
  const toasts = useStoreState(store, (current) => current.state.toasts)
  return useMemo(
    () => ({
      toasts,
      add: store.add,
      close: store.close,
      update: store.update,
      promise: store.promise,
    }),
    [store, toasts],
  )
}

const visuallyHidden: CSSProperties = {
  position: 'absolute',
  width: 1,
  height: 1,
  margin: -1,
  padding: 0,
  overflow: 'hidden',
  clipPath: 'inset(50%)',
  whiteSpace: 'nowrap',
  border: 0,
}

// a modal dialog makes everything outside it inert, so while one is open the
// region renders inside the topmost, where its toasts still take a press
function useTopModalDialog() {
  const [top, setTop] = useState<HTMLDialogElement | null>(null)
  useEffect(() => {
    let opened = [...document.querySelectorAll('dialog')].filter((node) =>
      node.matches(':modal'),
    )
    setTop(opened.at(-1) ?? null)
    const observer = new MutationObserver((records) => {
      for (const { target } of records) {
        if (!(target instanceof HTMLDialogElement)) continue
        opened = opened.filter((node) => node !== target)
        if (target.matches(':modal')) opened.push(target)
      }
      opened = opened.filter((node) => node.matches(':modal'))
      setTop(opened.at(-1) ?? null)
    })
    observer.observe(document, { subtree: true, attributeFilter: ['open'] })
    return () => observer.disconnect()
  }, [])
  return top
}

const placed = style({
  position: 'fixed',
  top: 'auto',
  right: 'auto',
  bottom: 'auto',
  left: 'auto',
  margin: 0,
  maxWidth: VIEWPORT_WIDTH,
})

// the edges past the safe area, centered between both sides' gaps
function placement(position: ToastPosition, offset: ToastViewportProps['offset']) {
  const { top, right, bottom, left } = viewportOffsets(offset)
  const inset = (side: string) => `env(safe-area-inset-${side}, 0px)`
  const edge = (side: string, gap: number) => `calc(${inset(side)} + ${gap}px)`
  const vertical: CSSProperties = position.startsWith('top-')
    ? { top: edge('top', top) }
    : { bottom: edge('bottom', bottom) }
  const horizontal: CSSProperties = position.endsWith('-left')
    ? { left: edge('left', left) }
    : position.endsWith('-right')
      ? { right: edge('right', right) }
      : {
          left: edge('left', left),
          right: edge('right', right),
          marginLeft: 'auto',
          marginRight: 'auto',
        }
  return {
    width: `calc(100% - ${inset('left')} - ${inset('right')} - ${left + right}px)`,
    ...vertical,
    ...horizontal,
  } satisfies CSSProperties
}

export function Viewport({ children, offset, unstyled, ...props }: ToastViewportProps) {
  const { store, previousFocus, position } = useProvider('Viewport')
  const host = useTopModalDialog()
  const toasts = useStoreState(store, (current) => current.state.toasts)
  const expanded = useStoreState(store, (current) => current.expanded)
  const focused = useStoreState(store, (current) => current.state.focused)
  const element = useRef<HTMLElement | null>(null)
  // a leave while a toast animates out collapses once it is gone
  const leftWhileEnding = useFlag()
  const empty = toasts.length === 0
  const ending = toasts.some((toast) => toast.transitionStatus === 'ending')
  const newest = toasts.find((toast) => toast.transitionStatus !== 'ending')?.id

  const show = useCallback((node: HTMLElement | null) => {
    if (!node) return
    showPopoverSafely(node, undefined, () => true)
    return observeBounds(node)
  }, [])
  const ref = useMergedRefs(element, show)

  // a toast added after a popup opened shows above it. raising takes the region
  // out of the top layer and back, which restarts the motion of the toasts
  // already shown, so it is raised only over something else in the top layer
  useLayoutEffect(() => {
    const node = element.current
    if (!node || !newest || node.contains(document.activeElement)) return
    const covered = Array.from(
      document.querySelectorAll(':popover-open, dialog:modal'),
    ).some((layer) => layer !== node)
    if (!covered) return
    node.hidePopover()
    showPopoverSafely(node, undefined, () => true)
  }, [newest])

  useEffect(() => {
    if (!ending && leftWhileEnding.take()) store.interact({ hovering: false })
  }, [ending, store, leftWhileEnding])

  useEffect(() => {
    const node = element.current
    if (!node || empty) return
    const onKeyDown = (event: globalThis.KeyboardEvent) => {
      // F6 from inside the region leaves where it came from as it was
      if (
        event.key !== 'F6' ||
        (event.target instanceof Node && node.contains(event.target))
      )
        return
      event.preventDefault()
      previousFocus.current =
        document.activeElement instanceof HTMLElement ? document.activeElement : null
      node.focus({ preventScroll: true })
      store.interact({ focused: true })
    }
    const onBlur = (event: FocusEvent) => {
      if (event.target === window) store.interact({ windowFocused: false })
    }
    const onFocus = (event: FocusEvent) => {
      if (event.target === window) store.interact({ windowFocused: true })
    }
    // a touch outside ends the interaction
    const onPointerDown = (event: globalThis.PointerEvent) => {
      if (event.pointerType !== 'touch') return
      if (event.target instanceof Node && node.contains(event.target)) return
      store.interact({ hovering: false, focused: false })
    }
    window.addEventListener('keydown', onKeyDown)
    window.addEventListener('blur', onBlur, true)
    window.addEventListener('focus', onFocus, true)
    document.addEventListener('pointerdown', onPointerDown, true)
    return () => {
      window.removeEventListener('keydown', onKeyDown)
      window.removeEventListener('blur', onBlur, true)
      window.removeEventListener('focus', onFocus, true)
      document.removeEventListener('pointerdown', onPointerDown, true)
    }
  }, [empty, host, store, previousFocus])

  const enter = () => {
    leftWhileEnding.set(false)
    if (!store.state.hovering) store.interact({ hovering: true })
  }
  const focusIn = () => {
    const active = document.activeElement
    if (store.state.focused || !(active instanceof HTMLElement)) return
    // a click inside does not expand it, keyboard focus does
    if (focusVisible(active)) store.interact({ focused: true })
  }
  const frontmost = toasts[0]?.height
  const high = toasts.filter(
    (toast) => toast.priority === 'high' && toast.transitionStatus !== 'ending',
  )
  const state = { expanded }
  const viewportStyle: CSSProperties &
    Partial<Record<'--toast-frontmost-height', string>> = {
    // the region is a popover only to reach the top layer, so it drops the popover's own box
    padding: 0,
    border: 0,
    background: 'transparent',
    color: 'inherit',
    overflow: 'visible',
    '--toast-frontmost-height': frontmost ? `${frontmost}px` : undefined,
  }
  const region = renderPart(
    'div',
    state,
    {
      ...stateAttributes(state),
      ref,
      popover: 'manual',
      'data-one-ui-toasts': '',
      tabIndex: -1,
      role: 'region',
      'aria-live': 'polite',
      'aria-atomic': false,
      'aria-relevant': 'additions text',
      'aria-label': 'Notifications',
      style: unstyled
        ? viewportStyle
        : [placed, viewportStyle, placement(position, offset)],
      onMouseEnter: enter,
      onMouseMove: enter,
      onMouseLeave: () => {
        if (store.state.toasts.some((toast) => toast.transitionStatus === 'ending')) {
          leftWhileEnding.set(true)
        } else store.interact({ hovering: false })
      },
      onFocus: focusIn,
      onClick: focusIn,
      onBlur: (event) => {
        const next = event.relatedTarget
        if (!store.state.focused) return
        if (next instanceof Node && event.currentTarget.contains(next)) return
        store.interact({ focused: false })
      },
      onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
        if (
          event.key === 'Tab' &&
          event.shiftKey &&
          event.target === event.currentTarget
        ) {
          event.preventDefault()
          previousFocus.current?.focus({ preventScroll: true })
        }
      },
    },
    {
      ...props,
      children: (
        <>
          {children}
          {/* the region is polite, so a high priority toast is also an alert */}
          {!focused && high.length > 0 && (
            <div style={visuallyHidden}>
              {high.map((toast) => (
                <div key={toast.id} role="alert" aria-atomic>
                  <div>{toast.title}</div>
                  <div>{toast.description}</div>
                </div>
              ))}
            </div>
          )}
        </>
      ),
    },
    'toast.viewport',
  )
  const placedRegion = (
    <>
      <style href="one-ui-toast" precedence="one-ui">
        {TOAST_CSS}
      </style>
      {region}
    </>
  )
  return host ? createPortal(placedRegion, host) : placedRegion
}

// each toast in the default card, or in the app's content inside that card
export function List({ renderItem }: ToastListProps) {
  const { store, position, closeButton } = useProvider('List')
  const toasts = useStoreState(store, (current) => current.state.toasts)
  const expanded = useStoreState(store, (current) => current.expanded)
  return (
    <ToastStack
      Root={Root}
      store={store}
      toasts={toasts}
      position={position}
      expanded={expanded}
      closeButton={closeButton}
      native={false}
      renderItem={renderItem}
    />
  )
}

// Base UI's swipe: past 40px in an allowed direction it dismisses, a move in a
// direction that is not allowed is damped, the first move locks one axis when
// both are allowed, and turning back 10px cancels. a flick faster than 0.11px
// per ms also dismisses, as Sonner's does
const SWIPE_THRESHOLD = 40
const FLICK_VELOCITY = 0.11
const REVERSE_CANCEL_THRESHOLD = 10
const DAMPING = 0.5
const SWIPE_IGNORE = 'button,a,input,textarea,[role="button"],[data-swipe-ignore]'

type Point = { x: number; y: number }
type Transform = Point & { scale: number }

function displacement(direction: ToastSwipeDirection, x: number, y: number) {
  if (direction === 'up') return -y
  if (direction === 'down') return y
  if (direction === 'left') return -x
  return x
}

function currentTransform(element: HTMLElement): Transform {
  const matrix = new DOMMatrixReadOnly(getComputedStyle(element).transform)
  return { x: matrix.e, y: matrix.f, scale: Math.hypot(matrix.a, matrix.b) }
}

type RootVariables = CSSProperties &
  Record<'--toast-index' | '--toast-offset-y' | '--toast-swipe-movement-x', string> &
  Record<'--toast-swipe-movement-y', string> &
  Partial<Record<'--toast-height', string>>

function useSwipe(
  element: RefObject<HTMLElement | null>,
  directions: ToastSwipeDirection[],
  store: ToastStore,
  toastId: string,
) {
  const [swiping, setSwiping] = useState(false)
  const [direction, setDirection] = useState<ToastSwipeDirection>()
  const [drag, setDrag] = useState<{ offset: Point; from: Transform }>({
    offset: { x: 0, y: 0 },
    from: { x: 0, y: 0, scale: 1 },
  })
  const gesture = useRef<{
    pointer: number
    startTime: number
    touch: boolean
    start: Point
    baseline: Point
    from: Transform
    offset: Point
    real: boolean
    lock: 'horizontal' | 'vertical' | undefined
    intended: ToastSwipeDirection | undefined
    max: number
    canceled: boolean
    firstMove: boolean
    stop: () => void
  } | null>(null)

  useEffect(() => {
    return () => {
      gesture.current?.stop()
      if (gesture.current?.touch) store.interact({ hovering: false })
    }
  }, [store])

  // a drag stops the page scrolling under it on iOS Safari
  useEffect(() => {
    const node = element.current
    if (!node || directions.length === 0) return
    const onTouchMove = (event: TouchEvent) => {
      if (gesture.current) event.preventDefault()
    }
    node.addEventListener('touchmove', onTouchMove, { passive: false })
    return () => node.removeEventListener('touchmove', onTouchMove)
  }, [element, directions.length])

  const end = (event: globalThis.PointerEvent) => {
    const current = gesture.current
    if (!current || event.pointerId !== current.pointer) return
    current.stop()
    gesture.current = null
    setSwiping(false)
    if (current.touch) store.interact({ hovering: false })
    else {
      const viewport = element.current?.closest('[data-one-ui-toasts]')
      const box = viewport && observedBounds(viewport)
      if (
        !box ||
        event.clientX < box.left ||
        event.clientX > box.right ||
        event.clientY < box.top ||
        event.clientY > box.bottom
      )
        store.interact({ hovering: false })
    }
    const back = () => {
      setDrag({ offset: { x: current.from.x, y: current.from.y }, from: current.from })
      setDirection(undefined)
    }
    if (event.type === 'pointercancel' || current.canceled) {
      back()
      return
    }
    const dx = current.offset.x - current.from.x
    const dy = current.offset.y - current.from.y
    const { intended } = current
    const elapsed = event.timeStamp - current.startTime
    const flicked =
      intended && elapsed > 0 && displacement(intended, dx, dy) / elapsed > FLICK_VELOCITY
    const dismiss =
      directions.find((candidate) => displacement(candidate, dx, dy) > SWIPE_THRESHOLD) ??
      (flicked ? intended : undefined)
    if (!dismiss) {
      back()
      return
    }
    setDirection(dismiss)
    store.close(toastId)
  }

  const onPointerDown = (event: PointerEvent<HTMLElement>) => {
    if (event.button !== 0 || directions.length === 0 || gesture.current) return
    if (event.target instanceof Element && event.target.closest(SWIPE_IGNORE)) return
    const node = event.currentTarget
    const from = currentTransform(node)
    node.setPointerCapture(event.pointerId)
    const controller = new AbortController()
    gesture.current = {
      pointer: event.pointerId,
      startTime: event.timeStamp,
      touch: event.pointerType === 'touch',
      start: { x: event.clientX, y: event.clientY },
      baseline: { x: event.clientX, y: event.clientY },
      from,
      offset: { x: from.x, y: from.y },
      real: false,
      lock: undefined,
      intended: undefined,
      max: 0,
      canceled: false,
      firstMove: event.pointerType === 'touch',
      stop: () => controller.abort(),
    }
    document.addEventListener('pointerup', end, { signal: controller.signal })
    document.addEventListener('pointercancel', end, { signal: controller.signal })
    store.interact({ hovering: true })
    setDrag({ offset: { x: from.x, y: from.y }, from })
    setSwiping(true)
  }

  const onPointerMove = (event: PointerEvent<HTMLElement>) => {
    const current = gesture.current
    if (!current || event.pointerId !== current.pointer) return
    // keeps Safari from selecting text
    event.preventDefault()
    const { clientX, clientY, movementX, movementY } = event
    // iOS reports the first move late, so the drag starts there
    if (current.firstMove) {
      current.start = { x: clientX, y: clientY }
      current.firstMove = false
    }
    const { baseline } = current
    if (
      (movementY < 0 && clientY > baseline.y) ||
      (movementY > 0 && clientY < baseline.y)
    ) {
      current.baseline = { x: baseline.x, y: clientY }
    }
    if (
      (movementX < 0 && clientX > baseline.x) ||
      (movementX > 0 && clientX < baseline.x)
    ) {
      current.baseline = { x: clientX, y: current.baseline.y }
    }
    const dx = clientX - current.start.x
    const dy = clientY - current.start.y
    const horizontal = directions.includes('left') || directions.includes('right')
    const vertical = directions.includes('up') || directions.includes('down')
    if (!current.real && Math.hypot(dx, dy) >= 1) {
      current.real = true
      if (horizontal && vertical) {
        current.lock = Math.abs(dx) > Math.abs(dy) ? 'horizontal' : 'vertical'
      }
    }
    if (!current.intended) {
      const candidate: ToastSwipeDirection | undefined =
        current.lock === 'vertical'
          ? dy > 0
            ? 'down'
            : dy < 0
              ? 'up'
              : undefined
          : current.lock === 'horizontal'
            ? dx > 0
              ? 'right'
              : dx < 0
                ? 'left'
                : undefined
            : Math.abs(dx) >= Math.abs(dy)
              ? dx > 0
                ? 'right'
                : 'left'
              : dy > 0
                ? 'down'
                : 'up'
      if (candidate && directions.includes(candidate)) {
        current.intended = candidate
        current.max = displacement(candidate, dx, dy)
        setDirection(candidate)
      }
    } else {
      const moved = displacement(
        current.intended,
        clientX - current.baseline.x,
        clientY - current.baseline.y,
      )
      const twoWay =
        (directions.includes('left') && directions.includes('right')) ||
        (directions.includes('up') && directions.includes('down'))
      current.max = Math.max(current.max, moved)
      if (moved > SWIPE_THRESHOLD) {
        current.canceled = false
        setDirection(current.intended)
      } else if (!twoWay && current.max - moved >= REVERSE_CANCEL_THRESHOLD) {
        current.canceled = true
      }
    }
    const damp = (delta: number) => Math.sign(delta) * Math.abs(delta) ** DAMPING
    const dampX =
      (dx > 0 && !directions.includes('right')) ||
      (dx < 0 && !directions.includes('left'))
    const dampY =
      (dy > 0 && !directions.includes('down')) || (dy < 0 && !directions.includes('up'))
    current.offset = {
      x:
        current.from.x +
        (current.lock !== 'vertical' && horizontal ? (dampX ? damp(dx) : dx) : 0),
      y:
        current.from.y +
        (current.lock !== 'horizontal' && vertical ? (dampY ? damp(dy) : dy) : 0),
    }
    setDrag({ offset: current.offset, from: current.from })
  }
  return { swiping, direction, drag, onPointerDown, onPointerMove }
}

export function Root({
  toast,
  swipeDirection = ['down', 'right'],
  ...props
}: PartProps<ToastRootState> & {
  toast: ToastObject
  swipeDirection?: ToastSwipeDirection | ToastSwipeDirection[]
}) {
  const { store, elements, previousFocus } = useProvider('Root')
  const directions = Array.isArray(swipeDirection) ? swipeDirection : [swipeDirection]
  const expanded = useStoreState(store, (current) => current.expanded)
  const focused = useStoreState(store, (current) => current.state.focused)
  const position = useStoreState(store, (current) => {
    let visible = 0
    let offset = 0
    for (const [index, item] of current.state.toasts.entries()) {
      if (item.id === toast.id) {
        return `${item.transitionStatus === 'ending' ? index : visible} ${offset}`
      }
      offset += item.height ?? 0
      if (item.transitionStatus !== 'ending') visible += 1
    }
    return '0 0'
  })
  const [index, offsetY] = position.split(' ').map(Number)
  const element = useRef<HTMLElement | null>(null)
  const [titleId, setTitleId] = useState<string>()
  const [descriptionId, setDescriptionId] = useState<string>()
  const { swiping, direction, drag, onPointerDown, onPointerMove } = useSwipe(
    element,
    directions,
    store,
    toast.id,
  )
  const ending = toast.transitionStatus === 'ending'

  const register = useCallback(
    (node: HTMLElement | null) => {
      if (!node) return
      elements.set(toast.id, node)
      return () => {
        elements.delete(toast.id)
      }
    },
    [elements, toast.id],
  )
  const ref = useMergedRefs(element, register)

  // the natural height, measured with any height the app set while collapsed
  // undone
  useLayoutEffect(() => {
    const node = element.current
    if (!node || ending) return
    const height = node.style.height
    node.style.height = 'auto'
    const natural = node.offsetHeight
    node.style.height = height
    store.measured(toast.id, natural)
  }, [store, toast.id, toast.updateKey, ending])

  useEffect(() => {
    const node = element.current
    if (!ending || !node) return
    // focus leaves a closing toast for the next one, or where F6 came from
    const active = document.activeElement
    if (active instanceof HTMLElement && node.contains(active) && focusVisible(active)) {
      const open = store.state.toasts.filter(
        (item) => item.transitionStatus !== 'ending' && !item.limited,
      )
      const next = open.map((item) => elements.get(item.id)).find(Boolean)
      ;(next ?? previousFocus.current)?.focus({ preventScroll: true })
    }
    let live = true
    const frame = requestAnimationFrame(() => {
      void animationsFinished(node).then(() => {
        if (live) store.remove(toast.id)
      })
    })
    return () => {
      live = false
      cancelAnimationFrame(frame)
    }
  }, [ending, store, toast.id, elements, previousFocus])

  const high = toast.priority === 'high'
  const state: ToastRootState = {
    expanded,
    limited: toast.limited ?? false,
    type: toast.type,
    swiping,
    swipeDirection: direction,
  }
  const style: RootVariables = {
    // while swiping it holds its drawn transform rather than the app's
    transition: swiping ? 'none' : undefined,
    transform: swiping
      ? `translateX(${drag.offset.x}px) translateY(${drag.offset.y}px) scale(${drag.from.scale})`
      : undefined,
    '--toast-swipe-movement-x': `${drag.offset.x - drag.from.x}px`,
    '--toast-swipe-movement-y': `${drag.offset.y - drag.from.y}px`,
    '--toast-index': String(index),
    '--toast-offset-y': `${offsetY}px`,
    '--toast-height': toast.height ? `${toast.height}px` : undefined,
  }
  const context = useMemo<RootContextValue>(
    () => ({
      toast,
      store,
      visibleIndex: index,
      expanded,
      setTitleId,
      setDescriptionId,
    }),
    [toast, store, index, expanded],
  )
  return (
    <RootContext value={context}>
      {renderPart(
        'div',
        state,
        {
          ...stateAttributes({
            expanded,
            limited: state.limited,
            type: toast.type,
            swiping,
            swipeDirection: direction,
          }),
          ref,
          // a leaving toast is hidden at once, and the app's css runs its exit
          hidden: ending || undefined,
          role: high ? 'alertdialog' : 'dialog',
          tabIndex: 0,
          'aria-modal': false,
          'aria-labelledby': titleId,
          'aria-describedby': descriptionId,
          'aria-hidden': high && !focused ? true : undefined,
          inert: state.limited || undefined,
          style,
          onPointerDown,
          onPointerMove,
          onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
            if (event.key !== 'Escape') return
            // the Escape is the toast's, so a dialog around it stays open
            event.preventDefault()
            store.close(toast.id)
          },
        },
        props,
      )}
    </RootContext>
  )
}
