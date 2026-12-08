import { AppState } from '@one/runtime/one/apple-lifecycle.ios'
import {
  createContext,
  use,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  useSyncExternalStore,
} from 'react'
import { Gestures, useGesture } from '../platform/gestures.native'
import { useReducedMotion } from '../platform/useReducedMotion'
import { useValue } from '../platform/valueHooks'
import { Values } from '../platform/valueNamespace'
import { useWindowWidth } from '../platform/windowSize.ios'
import { useSafeAreaInsets } from '../router/safeArea'
import { renderPart, stateAttributes, useMergedRefs, type PartProps } from './parts'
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
  type ToastRootState as SharedRootState,
  type ToastSwipeDirection,
  type ToastViewportProps,
  type UseToastManager,
} from './toastTypes'
import type { CSSProperties } from '../jsx'

// ios: the web parts' elements, queue and timers, without what needs a mouse,
// a keyboard or the top layer: no F6, hover expansion or popover. the Viewport
// is a polite live region and a high priority toast also speaks from an
// assertive one, as web's alert copy does. a finger resting on a toast holds
// the timers and the app's going to the background holds them as a blurred
// window does. One's pan follows the finger with web's thresholds and springs
// back on the compositor; a dismissed toast leaves once the app's exit
// animation has finished. unless unstyled the Viewport sits at the Provider's
// position past the safe area, and List draws the default banners.

export { Action, Close, Content, Description, Title } from './toastContent'
export { createToastManager } from './toastStore'
export type {
  ToastAddOptions,
  ToastCloseReason,
  ToastContentState,
  ToastListProps,
  ToastManager,
  ToastObject,
  ToastPartState,
  ToastPosition,
  ToastPromiseOptions,
  ToastProviderProps,
  ToastSwipeDirection,
  ToastUpdateOptions,
  ToastViewportProps,
  ToastViewportState,
  UseToastManager,
} from './toastTypes'

type ProviderValue = {
  store: ToastStore
  position: ToastPosition
  closeButton: boolean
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

const IS_MACOS = process.env.VXRN_PLATFORM === 'macos'

export function Provider({
  timeout = TOAST_TIMEOUT,
  limit = TOAST_LIMIT,
  toastManager,
  position = IS_MACOS ? 'bottom-right' : 'top-center',
  closeButton = IS_MACOS,
  children,
}: ToastProviderProps) {
  const [store] = useState(() => new ToastStore(timeout, limit))
  const value = useMemo<ProviderValue>(
    () => ({ store, position, closeButton }),
    [store, position, closeButton],
  )
  useLayoutEffect(() => store.configure(timeout, limit), [store, timeout, limit])
  useEffect(() => () => store.dispose(), [store])
  useEffect(
    () => (toastManager ? store.follow(toastManager) : undefined),
    [store, toastManager],
  )
  useEffect(
    () =>
      AppState.subscribe((state) =>
        store.interact({ windowFocused: state === 'active' }),
      ),
    [store],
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
  overflow: 'hidden',
}

// the core's styles take no env(), so the edges come from the window's safe area
function usePlacement(
  position: ToastPosition,
  offset: ToastViewportProps['offset'],
  active: boolean,
) {
  const windowWidth = useWindowWidth(active)
  const insets = useSafeAreaInsets()
  const { top, right, bottom, left } = viewportOffsets(offset)
  const start = insets.left + left
  const room = Math.max(0, windowWidth - insets.right - right - start)
  const width = Math.max(0, Math.min(VIEWPORT_WIDTH, room))
  return {
    position: 'absolute',
    zIndex: 300000,
    width,
    left: position.endsWith('-left')
      ? start
      : position.endsWith('-right')
        ? start + room - width
        : start + (room - width) / 2,
    ...(position.startsWith('top-')
      ? { top: insets.top + top }
      : { bottom: insets.bottom + bottom }),
  } satisfies CSSProperties
}

export function Viewport({ children, offset, unstyled, ...props }: ToastViewportProps) {
  const { store, position } = useProvider('Viewport')
  const toasts = useStoreState(store, (current) => current.state.toasts)
  const expanded = useStoreState(store, (current) => current.expanded)
  const placement = usePlacement(position, offset, !unstyled && toasts.length > 0)
  const high = toasts.filter(
    (toast) => toast.priority === 'high' && toast.transitionStatus !== 'ending',
  )
  const state = { expanded }
  return (
    <>
      {renderPart(
        'div',
        state,
        {
          ...stateAttributes(state),
          role: 'region',
          'aria-live': 'polite',
          'aria-label': 'Notifications',
          style: unstyled ? undefined : placement,
          ...(IS_MACOS
            ? {
                onPointerEnter: () => store.interact({ hovering: true }),
                onPointerLeave: () => store.interact({ hovering: false }),
              }
            : undefined),
        },
        { ...props, children },
        'toast.viewport',
      )}
      <div aria-live="assertive" style={visuallyHidden}>
        {high.map((toast) => (
          <div key={toast.id}>
            <div>{toast.title}</div>
            <div>{toast.description}</div>
          </div>
        ))}
      </div>
    </>
  )
}

// the stacking web reads from css variables, which the core's styles do not take
export type ToastRootState = SharedRootState & {
  index: number
  offsetY: number
  height: number | undefined
}

// each toast in the default banner, or in the app's content inside that banner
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
      native
      renderItem={renderItem}
    />
  )
}

// Base UI's swipe: past 40px in an allowed direction it dismisses, a move in a
// direction that is not allowed is damped, the first move locks one axis when
// both are allowed, and turning back 10px cancels
const SWIPE_THRESHOLD = 40
const FLICK_VELOCITY = 110
const REVERSE_CANCEL_THRESHOLD = 10
const DAMPING = 0.5

function displacement(direction: ToastSwipeDirection, x: number, y: number) {
  if (direction === 'up') return -y
  if (direction === 'down') return y
  if (direction === 'left') return -x
  return x
}

// one swipe's progress, kept out of render
function createSwipeTrack() {
  let origin = { x: 0, y: 0 }
  let lock: 'horizontal' | 'vertical' | undefined
  let intended: ToastSwipeDirection | undefined
  let max = 0
  let canceled = false
  let offset = { x: 0, y: 0 }
  return {
    reset(x: number, y: number) {
      origin = { x, y }
      lock = undefined
      intended = undefined
      max = 0
      canceled = false
      offset = { x: 0, y: 0 }
    },
    // the offset to draw, and the direction when this move first picks one
    move(directions: ToastSwipeDirection[], x: number, y: number) {
      const dx = x - origin.x
      const dy = y - origin.y
      const horizontal = directions.includes('left') || directions.includes('right')
      const vertical = directions.includes('up') || directions.includes('down')
      if (!lock && horizontal && vertical) {
        lock = Math.abs(dx) > Math.abs(dy) ? 'horizontal' : 'vertical'
      }
      let picked: ToastSwipeDirection | undefined
      if (!intended) {
        const candidate: ToastSwipeDirection =
          lock === 'vertical' || (!lock && Math.abs(dy) > Math.abs(dx))
            ? dy > 0
              ? 'down'
              : 'up'
            : dx > 0
              ? 'right'
              : 'left'
        if (directions.includes(candidate)) {
          intended = candidate
          picked = candidate
        }
      }
      if (intended) {
        const moved = displacement(intended, dx, dy)
        max = Math.max(max, moved)
        const twoWay =
          (directions.includes('left') && directions.includes('right')) ||
          (directions.includes('up') && directions.includes('down'))
        if (moved > SWIPE_THRESHOLD) canceled = false
        else if (!twoWay && max - moved >= REVERSE_CANCEL_THRESHOLD) canceled = true
      }
      const damp = (delta: number) => Math.sign(delta) * Math.abs(delta) ** DAMPING
      const dampX =
        (dx > 0 && !directions.includes('right')) ||
        (dx < 0 && !directions.includes('left'))
      const dampY =
        (dy > 0 && !directions.includes('down')) || (dy < 0 && !directions.includes('up'))
      offset = {
        x: lock !== 'vertical' && horizontal ? (dampX ? damp(dx) : dx) : 0,
        y: lock !== 'horizontal' && vertical ? (dampY ? damp(dy) : dy) : 0,
      }
      return { offset, picked }
    },
    // the direction a finished swipe dismisses toward, if it went far enough
    dismissal(directions: ToastSwipeDirection[], velocity: { x: number; y: number }) {
      if (canceled) return undefined
      return (
        directions.find(
          (candidate) => displacement(candidate, offset.x, offset.y) > SWIPE_THRESHOLD,
        ) ??
        (intended && displacement(intended, velocity.x, velocity.y) > FLICK_VELOCITY
          ? intended
          : undefined)
      )
    },
  }
}

function useSwipe(directions: ToastSwipeDirection[], store: ToastStore, toastId: string) {
  const [swiping, setSwiping] = useState(false)
  const [direction, setDirection] = useState<ToastSwipeDirection>()
  const x = useValue(0)
  const y = useValue(0)
  const [track] = useState(createSwipeTrack)
  const reducedMotion = useReducedMotion()
  useEffect(() => () => store.press(toastId, false), [store, toastId])
  const ref = useGesture(
    Gestures.pan({
      minDist: 4,
      onBegin: ({ windowX, windowY }) => {
        // the native pan rebases translation when it crosses its slop.
        track.reset(windowX, windowY)
        // a finger resting on the toast holds the timers
        store.press(toastId, true)
      },
      onStart: () => setSwiping(true),
      onChange: ({ windowX, windowY }) => {
        const { offset, picked } = track.move(directions, windowX, windowY)
        if (picked) setDirection(picked)
        x.set(offset.x)
        y.set(offset.y)
      },
      onEnd: ({ windowX, windowY, velocity }, success) => {
        // the release can be the first sample after activation.
        if (success) track.move(directions, windowX, windowY)
        const dismiss = success ? track.dismissal(directions, velocity) : undefined
        if (dismiss) {
          setDirection(dismiss)
          store.close(toastId)
          return
        }
        setDirection(undefined)
        if (reducedMotion) {
          x.set(0)
          y.set(0)
        } else {
          void x.setSource(Values.spring(0))
          void y.setSource(Values.spring(0))
        }
      },
      onFinalize: () => {
        setSwiping(false)
        store.press(toastId, false)
      },
    }),
  )
  return { swiping, direction, motion: { translateX: x, translateY: y }, ref }
}

export function Root({
  toast,
  swipeDirection = ['down', 'right'],
  ref: callerRef,
  ...props
}: PartProps<ToastRootState> & {
  toast: ToastObject
  swipeDirection?: ToastSwipeDirection | ToastSwipeDirection[]
}) {
  const { store } = useProvider('Root')
  const directions = Array.isArray(swipeDirection) ? swipeDirection : [swipeDirection]
  const expanded = useStoreState(store, (current) => current.expanded)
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
  const [indexText, offsetText] = position.split(' ')
  const index = Number(indexText)
  const offsetY = Number(offsetText)
  const [titleId, setTitleId] = useState<string>()
  const [descriptionId, setDescriptionId] = useState<string>()
  const element = useRef<HTMLElement | null>(null)
  const {
    swiping,
    direction,
    motion,
    ref: swipeRef,
  } = useSwipe(directions, store, toast.id)
  const elementRef = useMergedRefs(element, callerRef)
  const ref = useMergedRefs<HTMLElement>(
    elementRef,
    directions.length ? swipeRef : undefined,
  )
  const ending = toast.transitionStatus === 'ending'

  useLayoutEffect(() => {
    if (ending) return
    const node = element.current
    if (node) store.measured(toast.id, node.offsetHeight)
    else store.started(toast.id)
  }, [ending, store, toast.id, toast.updateKey])

  useEffect(() => {
    const node = element.current
    if (!ending || !node) return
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
  }, [ending, store, toast.id])

  const limited = toast.limited ?? false
  const state: ToastRootState = {
    expanded,
    limited,
    type: toast.type,
    swiping,
    swipeDirection: direction,
    index,
    offsetY,
    height: toast.height,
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
            limited,
            type: toast.type,
            swiping,
            swipeDirection: direction,
          }),
          ref,
          motion,
          // a leaving toast is hidden at once, and the app's css runs its exit
          hidden: ending || undefined,
          role: toast.priority === 'high' ? 'alertdialog' : 'dialog',
          tabIndex: IS_MACOS && !limited ? 0 : undefined,
          'aria-modal': false,
          'aria-labelledby': titleId,
          'aria-describedby': descriptionId,
          'aria-hidden': limited || undefined,
          style: { pointerEvents: limited ? 'none' : undefined },
          ...(IS_MACOS
            ? {
                onFocus: () => store.interact({ focused: true }),
                onBlur: () => store.interact({ focused: false }),
              }
            : undefined),
          onKeyDown: (event: { key: string; preventDefault?: () => void }) => {
            if (event.key !== 'Escape') return
            event.preventDefault?.()
            store.close(toast.id)
          },
        },
        props,
      )}
    </RootContext>
  )
}
