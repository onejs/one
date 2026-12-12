import {
  useCallback,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  useSyncExternalStore,
  type ReactElement,
  type ReactNode,
  type RefObject,
} from 'react'
import { renderPart, stateAttributes, type PartProps } from '../parts'
import { flushPopupChanges } from './flushPopupChanges'
import {
  centerOf,
  glide,
  glideFrom,
  rectCenter,
  untransformedRect,
  transformOrigin,
} from './glide'
import { type PopoverEngine, type PopupSide } from './popover'
import {
  PopupHandle,
  storeOf,
  type PopupRootEvents,
  type PopupSnapshot,
  type PopupStore,
} from './popupHandle'

// web: one popup shared by many triggers, as Tooltip and Popover do it. moving
// to another trigger while the popup is shown lays it out there, then glides it
// over from where it was drawn (`glide`), while a Viewport keeps a copy of the
// last content beside the new one; an Arrow follows the active trigger.

type Previous = {
  nodes: Node[]
  width: number
  height: number
  direction?: string
  key?: number
}

// Base UI's activation direction: where the new trigger sits from the last, as
// "left" or "right" and "up" or "down", within 5px counting as neither
function activationDirection(from: Element, to: Element) {
  const a = centerOf(from)
  const b = centerOf(to)
  const word = (value: number, positive: string, negative: string) =>
    value > 5 ? positive : value < -5 ? negative : ''
  return `${word(b.x - a.x, 'right', 'left')} ${word(b.y - a.y, 'down', 'up')}`
}

export type SharedPopup<Payload, Events extends PopupRootEvents> = {
  store: PopupStore<Payload, Events>
  snapshot: PopupSnapshot<Payload>
  previous: Previous | null
  moveTo: (id: string, show: () => void, from?: HTMLElement | null) => void
  registerViewport: (capture: () => Previous | null) => () => void
  popupElement: RefObject<HTMLElement | null>
}

export function useSharedPopup<Payload, Events extends PopupRootEvents>({
  handle,
  engine,
  popupElement,
  disabled,
  placementAnchor,
}: {
  handle: PopupHandle<Payload, Events> | undefined
  engine: Pick<
    PopoverEngine<string>,
    'open' | 'popupId' | 'anchorName' | 'place' | 'triggerRef'
  >
  popupElement: RefObject<HTMLElement | null>
  disabled: boolean
  placementAnchor?: () => HTMLElement | null
}): SharedPopup<Payload, Events> {
  const [ownHandle] = useState(() => new PopupHandle<Payload, Events>())
  const store = storeOf(handle ?? ownHandle)
  const snapshot = useSyncExternalStore(store.subscribe, store.get, store.get)
  const { open, popupId, anchorName, place, triggerRef } = engine
  const viewport = useRef<(() => Previous | null) | null>(null)
  const switches = useRef(0)
  const [previous, setPrevious] = useState<Previous | null>(null)

  useLayoutEffect(() => {
    store.set({
      open,
      disabled,
      popupId,
      anchorName: placementAnchor ? undefined : anchorName,
    })
  }, [store, open, disabled, popupId, anchorName, placementAnchor])

  const moveTo = useCallback(
    (id: string, show: () => void, handover?: HTMLElement | null) => {
      const entry = store.triggers.get(id)
      const trigger = entry?.element
      const popup = popupElement.current
      if (!entry || !trigger || !popup) return
      const shown = popup.matches(':popover-open')
      const before = store.snapshot.activeId
      if (shown && before === id) return
      const fromElement = shown ? popup : (handover ?? null)
      const from = fromElement
        ? glideFrom(fromElement, shown ? triggerRef.current : null)
        : null
      const beforeTrigger =
        before === undefined ? null : store.triggers.get(before)?.element
      const leaving = shown ? viewport.current?.() : null
      const anchor = placementAnchor?.() ?? trigger
      triggerRef.current = anchor
      flushPopupChanges(() => {
        store.set({ activeId: id, payload: entry.payload })
        switches.current += 1
        setPrevious(
          leaving
            ? {
                ...leaving,
                key: switches.current,
                direction: beforeTrigger
                  ? activationDirection(beforeTrigger, trigger)
                  : undefined,
              }
            : null,
        )
      })
      if (!shown) show()
      if (!from) return
      const run = switches.current
      void glide(popup, from, anchor).then((settled) => {
        if (!settled || switches.current !== run) return
        setPrevious(null)
        place()
        transformOrigin(popup, anchor)
      })
    },
    [store, popupElement, triggerRef, place, placementAnchor],
  )

  const registerViewport = useCallback((capture: () => Previous | null) => {
    viewport.current = capture
    return () => {
      if (viewport.current === capture) viewport.current = null
    }
  }, [])

  return useMemo(
    () => ({ store, snapshot, previous, moveTo, registerViewport, popupElement }),
    [store, snapshot, previous, moveTo, registerViewport, popupElement],
  )
}

export type ViewportState = {
  activationDirection: string | undefined
  transitioning: boolean
  instant: boolean
}

// Base UI's viewport: while the active trigger changes, a `data-previous` copy of
// the last content sits beside the `data-current` one, sized by `--popup-width` and
// `--popup-height`, so the app can fade or slide one into the other
export function useViewport(
  shared: Pick<SharedPopup<unknown, PopupRootEvents>, 'registerViewport' | 'previous'> & {
    activeId: string | undefined
    instant: boolean
  },
  { children, ...props }: PartProps<ViewportState> & { children?: ReactNode },
): ReactElement {
  const current = useRef<HTMLDivElement | null>(null)
  const previousLayer = useRef<HTMLDivElement | null>(null)
  const { registerViewport, previous, activeId, instant } = shared
  useLayoutEffect(
    () =>
      registerViewport(() => {
        const container = current.current
        if (!container) return null
        return {
          nodes: Array.from(container.childNodes, (node) => node.cloneNode(true)),
          width: container.offsetWidth,
          height: container.offsetHeight,
        }
      }),
    [registerViewport],
  )
  useLayoutEffect(() => {
    const layer = previousLayer.current
    if (!layer || !previous) return
    layer.replaceChildren(...previous.nodes)
    layer.style.setProperty('--popup-width', `${previous.width}px`)
    layer.style.setProperty('--popup-height', `${previous.height}px`)
  }, [previous])
  const state: ViewportState = {
    activationDirection: previous?.direction,
    transitioning: Boolean(previous),
    instant,
  }
  return renderPart(
    'div',
    state,
    {
      ...stateAttributes(state),
      children: (
        <>
          {previous ? (
            <div
              key={`previous-${previous.key}`}
              ref={previousLayer}
              data-previous=""
              inert
              style={{ position: 'absolute' }}
            />
          ) : null}
          <div key={activeId} ref={current} data-current="">
            {children}
          </div>
        </>
      ),
    },
    props,
  )
}

// placed from the popup's center onto the active trigger's, as far as the popup
// reaches, so it points at the trigger when shifted to fit and while resizing
export function usePopupArrow({
  open,
  activeId,
  side,
  popupElement,
  triggerRef,
}: {
  open: boolean
  activeId: string | undefined
  side: PopupSide | undefined
  popupElement: RefObject<HTMLElement | null>
  triggerRef: RefObject<HTMLElement | null>
}) {
  const [arrow, setArrow] = useState<HTMLElement | null>(null)
  useLayoutEffect(() => {
    const popup = popupElement.current
    const trigger = triggerRef.current
    if (!open || !arrow || !popup || !trigger) return
    const inline = side === 'inline-start' || side === 'inline-end'
    let box: ResizeObserverSize | undefined
    let size = 0
    const positions = new IntersectionObserver((entries) => {
      positions.disconnect()
      const drawn = entries.find((entry) => entry.target === popup)
      const anchor = entries.find((entry) => entry.target === trigger)
      if (!box || !drawn || !anchor) return
      const style = getComputedStyle(popup)
      const center = rectCenter(
        untransformedRect(drawn.boundingClientRect, style, box.inlineSize, box.blockSize),
      )
      const target = rectCenter(anchor.boundingClientRect)
      const offset = inline ? target.y - center.y : target.x - center.x
      // the arrow stays clear of the rounded corners at either end of its edge
      const near = inline ? target.x < center.x : target.y < center.y
      const corner = (vertical: 'top' | 'bottom', horizontal: 'left' | 'right') =>
        parseFloat(style.getPropertyValue(`border-${vertical}-${horizontal}-radius`)) || 0
      const start = inline
        ? corner('top', near ? 'left' : 'right')
        : corner(near ? 'top' : 'bottom', 'left')
      const end = inline
        ? corner('bottom', near ? 'left' : 'right')
        : corner(near ? 'top' : 'bottom', 'right')
      // a square turned on its corner, centred on the edge facing the trigger, so
      // a skin draws it with a size and a fill
      for (const inset of ['top', 'right', 'bottom', 'left'])
        arrow.style.removeProperty(inset)
      arrow.style.setProperty(
        inline ? 'top' : 'left',
        `clamp(${start}px, calc(50% + ${offset - size / 2}px), calc(100% - ${size + end}px))`,
      )
      arrow.style.setProperty(
        inline ? (near ? 'left' : 'right') : near ? 'top' : 'bottom',
        '0',
      )
      const half = near ? '-50%' : '50%'
      arrow.style.setProperty('position', 'absolute')
      arrow.style.setProperty('rotate', '45deg')
      arrow.style.setProperty('translate', inline ? `${half} 0` : `0 ${half}`)
    })
    const observer = new ResizeObserver((entries) => {
      for (const entry of entries) {
        const dimensions = entry.borderBoxSize[0]
        if (!dimensions) continue
        if (entry.target === popup) box = dimensions
        else size = inline ? dimensions.blockSize : dimensions.inlineSize
      }
      positions.observe(popup)
      positions.observe(trigger)
    })
    observer.observe(popup, { box: 'border-box' })
    observer.observe(arrow, { box: 'border-box' })
    return () => {
      observer.disconnect()
      positions.disconnect()
    }
  }, [open, activeId, side, popupElement, triggerRef, arrow])
  return setArrow
}
