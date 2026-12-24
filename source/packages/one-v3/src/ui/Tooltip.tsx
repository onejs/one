import {
  createContext,
  use,
  useCallback,
  useEffect,
  useId,
  useImperativeHandle,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type FocusEvent,
  type PointerEvent,
  type ReactNode,
  type SyntheticEvent,
} from 'react'
import { renderPart, stateAttributes, useMergedRefs, type PartProps } from './parts'
import { glideFrom, type GlideFrom } from './primitives/glide'
import { trackHoverBridge } from './primitives/hoverBridge'
import { focusVisible, trackInputModality } from './primitives/inputModality'
import {
  placementStyle,
  popupStateAttributes,
  usePopoverEngine,
  type PopoverEngine,
  type PopupAlign,
  type PopupSide,
} from './primitives/popover'
import {
  PopupHandle,
  storeOf,
  useSharedTrigger,
  type PopupStore,
} from './primitives/popupHandle'
import {
  usePopupArrow,
  useSharedPopup,
  useViewport,
  type SharedPopup,
  type ViewportState,
} from './primitives/sharedPopup'
import {
  TOOLTIP_CLOSE_DELAY,
  TOOLTIP_DELAY,
  TOOLTIP_TIMEOUT,
  type TooltipDelays,
  type TooltipOpenChangeReason,
  type TooltipProviderProps,
  type TooltipRootOwnProps,
} from './tooltipTypes'

// keyboard focus, not a click, opens a tooltip
trackInputModality()

// web: Base UI's tooltip, the WAI-ARIA tooltip pattern on a popover="manual"
// element in the top layer, placed against its active trigger. a mouse resting
// on a trigger opens it after the delay and keyboard focus opens it at once; a
// leave, a blur, a press or Escape closes it, and the active trigger is
// described by it. a touch never opens it. a Root may have many triggers, inside
// it or tied to it by a handle, and while it is open, moving to another trigger
// glides the one popup there; under a Provider, one Root's popup handing over to
// another's glides the same way. the glide is the app's css transition on
// `translate`, and on `width: var(--popup-width)` for the size.

export type {
  TooltipActions,
  TooltipOpenChangeDetails,
  TooltipOpenChangeReason,
} from './tooltipTypes'

type Reason = TooltipOpenChangeReason

type ProviderValue = {
  delay: number
  closeDelay: number
  restDelay: number | undefined
  timeout: number
  // a tooltip opened within the timeout of another closing opens at once
  warm: () => boolean
  open: () => GroupMember | null
  // the last closed tooltip's position while still within the warm timeout
  lastFrom: () => GlideFrom | null
  // the provider shows one at a time, so opening one replaces the open one
  opened: (member: GroupMember) => GroupMember | null
  closed: (member: GroupMember, from: GlideFrom | null) => void
}

type GroupMember = { popup: () => HTMLElement | null; replace: () => void }

const ProviderContext = createContext<ProviderValue | null>(null)

// tooltips under one Provider share their delays and show one at a time, and
// while one is open or until the timeout passes after it closes, the next
// opens at once
export function Provider({
  delay = TOOLTIP_DELAY,
  closeDelay = TOOLTIP_CLOSE_DELAY,
  restDelay,
  timeout = TOOLTIP_TIMEOUT,
  children,
}: TooltipProviderProps) {
  // when a tooltip last closed, infinity while one is open
  const group = useRef<{
    lastClosed: number
    active: GroupMember | null
    lastFrom: GlideFrom | null
  }>({
    lastClosed: Number.NEGATIVE_INFINITY,
    active: null,
    lastFrom: null,
  })
  const value = useMemo<ProviderValue>(
    () => ({
      delay,
      closeDelay,
      restDelay,
      timeout,
      warm: () => performance.now() - group.current.lastClosed < timeout,
      open: () => group.current.active,
      lastFrom: () =>
        performance.now() - group.current.lastClosed < timeout
          ? group.current.lastFrom
          : null,
      opened: (member) => {
        const previous = group.current.active
        group.current = {
          lastClosed: Number.POSITIVE_INFINITY,
          active: member,
          lastFrom: null,
        }
        return previous === member ? null : previous
      },
      closed: (member, from) => {
        const { active } = group.current
        if (active && active !== member) return
        group.current = { lastClosed: performance.now(), active: null, lastFrom: from }
      },
    }),
    [delay, closeDelay, restDelay, timeout],
  )
  return <ProviderContext value={value}>{children}</ProviderContext>
}

// what a trigger asks of the Root it belongs to
type RootEvents = {
  enter: (id: string, event: PointerEvent<HTMLElement>, own: TooltipDelays) => void
  rest: (id: string, event: PointerEvent<HTMLElement>, own: TooltipDelays) => void
  leave: (event: PointerEvent<HTMLElement>, own: TooltipDelays) => void
  focus: (id: string, event: FocusEvent<HTMLElement>) => void
  blur: (event: FocusEvent<HTMLElement>) => void
  press: (event: PointerEvent<HTMLElement>) => void
  open: (id: string) => void
  close: () => void
}

// Base UI's handle: ties triggers rendered outside a Root to it by its `handle`
// prop, and opens or closes it from an event handler or an effect
export class Handle<Payload> extends PopupHandle<Payload, RootEvents> {}

export function createHandle<Payload>() {
  return new Handle<Payload>()
}

type TooltipContextValue = PopoverEngine<Reason> &
  Omit<SharedPopup<unknown, RootEvents>, 'store' | 'snapshot' | 'moveTo'> & {
    store: PopupStore<unknown, RootEvents>
    activeId: string | undefined
    // opened or closed as a handover within its Provider
    instant: boolean
    disableHoverablePopup: boolean
    // the pointer is on the popup, so nothing closes it
    hold: () => void
    leave: (event: PointerEvent<HTMLElement>) => void
  }

const TooltipContext = createContext<TooltipContextValue | null>(null)

function useTooltip(part: string) {
  const context = use(TooltipContext)
  if (!context) throw new Error(`Tooltip.${part} must be inside Tooltip.Root`)
  return context
}

export type TooltipRootProps<Payload> = Omit<TooltipRootOwnProps, 'children'> & {
  handle?: Handle<Payload>
  // a function of the active trigger's payload, for one popup shared by triggers
  children?: ReactNode | ((state: { payload: Payload | undefined }) => ReactNode)
}

export function Root<Payload>({
  handle,
  delay: rootDelay,
  closeDelay: rootCloseDelay,
  restDelay: rootRestDelay,
  onOpenChange,
  onOpenChangeComplete,
  actionsRef,
  disabled = false,
  disableHoverablePopup = false,
  children,
}: TooltipRootProps<Payload>) {
  const provider = use(ProviderContext)
  const pending = useRef<{
    timeout?: ReturnType<typeof setTimeout>
    frame?: number
    opening?: string
    stopBridge?: () => void
  }>({})
  const closeRef = useRef(() => {})
  const popupElement = useRef<HTMLElement | null>(null)
  const replaced = useRef(false)
  const [instant, setInstant] = useState(false)
  const [self] = useState<GroupMember>(() => ({
    popup: () => popupElement.current,
    replace: () => {
      replaced.current = true
      closeRef.current()
    },
  }))
  const engine = usePopoverEngine<Reason>({
    // a manual popover only toggles when the tooltip asks
    openReason: 'trigger-hover',
    dismissReason: 'trigger-hover',
    onOpenChange: (open, details) => {
      onOpenChange?.(open, details)
      const handedOver = replaced.current
      replaced.current = false
      if (details.canceled || !provider) return
      if (open) {
        const warm = provider.warm()
        provider.opened(self)?.replace()
        setInstant(warm)
      } else {
        const from =
          !handedOver && popupElement.current && popupElement.current.offsetWidth > 0
            ? glideFrom(popupElement.current)
            : null
        provider.closed(self, from)
        setInstant(handedOver)
      }
    },
    onOpenChangeComplete,
    focusOnOpen: () => undefined,
    returnFocus: false,
  })
  const { show, close, open, triggerRef } = engine
  const popupRef = useMergedRefs(engine.popupRef, popupElement)
  const shared = useSharedPopup({ handle, engine, popupElement, disabled })
  const { store, snapshot, moveTo } = shared

  const own = { delay: rootDelay, closeDelay: rootCloseDelay, restDelay: rootRestDelay }
  const latest = useRef({ own, provider, disableHoverablePopup, disabled })
  useEffect(() => {
    latest.current = { own, provider, disableHoverablePopup, disabled }
  })

  const cancel = useCallback(() => {
    const { timeout, frame, stopBridge } = pending.current
    clearTimeout(timeout)
    if (frame !== undefined) cancelAnimationFrame(frame)
    stopBridge?.()
    pending.current = {}
  }, [])

  const { value, events } = useMemo(() => {
    // the trigger's delays win over the root's, and the root's over the provider's
    const resolve = (trigger: TooltipDelays, key: keyof TooltipDelays) => {
      const now = latest.current
      return trigger[key] ?? now.own[key] ?? now.provider?.[key]
    }
    // a close with no delay waits a frame, so a pointer crossing straight onto
    // another trigger moves the popup there instead of closing and reopening it
    const closeSoon = (ms: number, run: () => void) => {
      cancel()
      if (ms > 0) pending.current.timeout = setTimeout(run, ms)
      else pending.current.frame = requestAnimationFrame(run)
    }
    const openAt = (reason: Reason, event: SyntheticEvent | undefined, id: string) => {
      cancel()
      if (latest.current.disabled) return
      const handingOver = latest.current.provider?.open()
      const handoverPopup =
        handingOver && handingOver !== self ? handingOver.popup() : null
      const handoverFrom = handoverPopup
        ? null
        : (latest.current.provider?.lastFrom() ?? null)
      moveTo(id, () => show(reason, event), handoverPopup, handoverFrom)
    }
    const startOpen = (
      id: string,
      event: PointerEvent<HTMLElement>,
      trigger: TooltipDelays,
    ) => {
      const rest = resolve(trigger, 'restDelay')
      const ms = rest ?? resolve(trigger, 'delay') ?? TOOLTIP_DELAY
      cancel()
      if (ms <= 0) {
        openAt('trigger-hover', event, id)
        return
      }
      pending.current.opening = id
      pending.current.timeout = setTimeout(() => openAt('trigger-hover', event, id), ms)
    }
    const leave = (event: PointerEvent<HTMLElement>, trigger: TooltipDelays) => {
      const popup = popupElement.current
      if (!popup?.matches(':popover-open')) {
        cancel()
        return
      }
      const ms = resolve(trigger, 'closeDelay') ?? TOOLTIP_CLOSE_DELAY
      const closeLater = () => closeSoon(ms, () => close('trigger-hover', event))
      if (latest.current.disableHoverablePopup) {
        closeLater()
        return
      }
      cancel()
      pending.current.stopBridge = trackHoverBridge(
        [triggerRef.current, popup],
        event,
        closeLater,
      )
    }
    const events: RootEvents = {
      enter: (id, event, trigger) => {
        if (latest.current.disabled) return
        const shown = popupElement.current?.matches(':popover-open')
        if (shown || latest.current.provider?.warm()) openAt('trigger-hover', event, id)
        else startOpen(id, event, trigger)
      },
      // with a rest delay, every move over the trigger starts the wait again
      rest: (id, event, trigger) => {
        if (pending.current.opening !== id || resolve(trigger, 'restDelay') === undefined)
          return
        startOpen(id, event, trigger)
      },
      leave,
      focus: (id, event) => {
        if (focusVisible(event.currentTarget)) openAt('trigger-focus', event, id)
      },
      blur: (event) => {
        // focus taken by a press inside a hoverable popup leaves it open
        const to = event.relatedTarget
        if (to instanceof Node && popupElement.current?.contains(to)) return
        closeSoon(0, () => close('trigger-focus', event))
      },
      press: (event) => {
        cancel()
        close('trigger-press', event)
      },
      open: (id) => openAt('imperative-action', undefined, id),
      close: () => {
        cancel()
        close('imperative-action', undefined)
      },
    }
    const value: TooltipContextValue = {
      ...engine,
      popupRef,
      store,
      activeId: snapshot.activeId,
      previous: shared.previous,
      registerViewport: shared.registerViewport,
      popupElement,
      instant,
      disableHoverablePopup,
      hold: cancel,
      leave: (event) => leave(event, {}),
    }
    return { value, events }
  }, [
    engine,
    popupRef,
    store,
    snapshot.activeId,
    shared.previous,
    shared.registerViewport,
    popupElement,
    moveTo,
    instant,
    disableHoverablePopup,
    cancel,
    show,
    close,
    triggerRef,
    self,
  ])
  useLayoutEffect(() => {
    return store.attach(events)
  }, [store, events])

  useEffect(() => {
    closeRef.current = () => {
      cancel()
      close('trigger-hover', undefined)
    }
  })
  useImperativeHandle(
    actionsRef,
    () => ({
      close: () => {
        cancel()
        close('imperative-action', undefined)
      },
    }),
    [cancel, close],
  )
  // a tooltip that turns disabled closes
  useEffect(() => {
    if (disabled && open) close('disabled', undefined)
  }, [disabled, open, close])
  // Escape closes it wherever focus is, since the popup never takes focus. the
  // tooltip is the topmost layer, so the dialog or popup under it stays open
  useEffect(() => {
    if (!open) return
    const onKeyDown = (event: KeyboardEvent) => {
      if (event.key !== 'Escape' || event.defaultPrevented) return
      event.preventDefault()
      cancel()
      close('escape-key', undefined)
    }
    document.addEventListener('keydown', onKeyDown)
    return () => document.removeEventListener('keydown', onKeyDown)
  }, [open, cancel, close])
  useEffect(() => cancel, [cancel])

  return (
    <TooltipContext value={value}>
      {typeof children === 'function'
        ? children({ payload: snapshot.payload })
        : children}
    </TooltipContext>
  )
}

export type TooltipTriggerState = { open: boolean; disabled: boolean }

export type TooltipTriggerProps<Payload> = PartProps<TooltipTriggerState> &
  TooltipDelays & {
    // ties a trigger outside its Root to it
    handle?: Handle<Payload>
    // what the Root's children function receives while this trigger is active
    payload?: Payload
  }

// chrome sends pointerenter to a control laid out under a still pointer, so a
// hover starts at the first move over the trigger, as it does natively
const hoveredTriggers = new WeakSet<Element>()

export function Trigger<Payload>({
  handle,
  payload,
  delay,
  closeDelay,
  restDelay,
  id: ownId,
  ...props
}: TooltipTriggerProps<Payload>) {
  const context = use(TooltipContext)
  const store = handle ? storeOf(handle) : context?.store
  if (!store)
    throw new Error('Tooltip.Trigger must be inside Tooltip.Root or have a handle')
  const generatedId = useId()
  const id = ownId ?? generatedId
  const { snapshot, active, open, setElement } = useSharedTrigger(store, id, payload)
  const own = { delay, closeDelay, restDelay }
  // a disabled control sends no leave or blur, so the tooltip it shows closes
  // when it turns disabled
  const disabled = props.disabled === true
  useEffect(() => {
    if (disabled && active && open) store.root?.close()
  }, [disabled, active, open, store])
  return renderPart(
    'button',
    { open, disabled: snapshot.disabled },
    {
      ...stateAttributes({ popupOpen: open }),
      ref: setElement,
      id,
      type: 'button',
      'aria-describedby': active && !snapshot.disabled ? snapshot.popupId : undefined,
      style: { anchorName: active ? snapshot.anchorName : undefined },
      onPointerMove: (event: PointerEvent<HTMLElement>) => {
        if (event.pointerType === 'touch') return
        if (hoveredTriggers.has(event.currentTarget)) store.root?.rest(id, event, own)
        else {
          hoveredTriggers.add(event.currentTarget)
          store.root?.enter(id, event, own)
        }
      },
      onPointerLeave: (event: PointerEvent<HTMLElement>) => {
        hoveredTriggers.delete(event.currentTarget)
        if (event.pointerType !== 'touch') store.root?.leave(event, own)
      },
      onPointerDown: (event: PointerEvent<HTMLElement>) => store.root?.press(event),
      onFocus: (event: FocusEvent<HTMLElement>) => store.root?.focus(id, event),
      onBlur: (event: FocusEvent<HTMLElement>) => store.root?.blur(event),
    },
    props,
    'tooltip.trigger',
  )
}

export type TooltipPopupState = {
  open: boolean
  instant: boolean
  side: PopupSide | undefined
  align: PopupAlign | undefined
}

function popupState(tooltip: TooltipContextValue): TooltipPopupState {
  return {
    open: tooltip.open,
    instant: tooltip.instant,
    side: tooltip.side,
    align: tooltip.align,
  }
}

export function Popup({
  side = 'top',
  align = 'center',
  sideOffset,
  alignOffset,
  collisionPadding,
  ...props
}: PartProps<TooltipPopupState> & {
  side?: PopupSide
  align?: PopupAlign
  sideOffset?: number
  alignOffset?: number
  collisionPadding?: number
}) {
  const tooltip = useTooltip('Popup')
  return renderPart(
    'div',
    popupState(tooltip),
    {
      ...stateAttributes({ ...popupStateAttributes(tooltip), instant: tooltip.instant }),
      ref: tooltip.popupRef,
      id: tooltip.popupId,
      popover: 'manual',
      role: 'tooltip',
      tabIndex: -1,
      style: {
        ...placementStyle(tooltip.anchorName, {
          side,
          align,
          sideOffset,
          alignOffset,
          collisionPadding,
        }),
        // a popover scrolls by default, which would clip the arrow; a tooltip never scrolls
        overflow: 'visible',
      },
      onPointerEnter: () => {
        if (!tooltip.disableHoverablePopup) tooltip.hold()
      },
      onPointerLeave: (event: PointerEvent<HTMLElement>) => {
        if (!tooltip.disableHoverablePopup) tooltip.leave(event)
      },
    },
    props,
    'tooltip.popup',
  )
}

export type TooltipViewportState = ViewportState

export function Viewport(
  props: PartProps<TooltipViewportState> & { children?: ReactNode },
) {
  return useViewport(useTooltip('Viewport'), props)
}

export function Arrow(props: PartProps<TooltipPopupState>) {
  const tooltip = useTooltip('Arrow')
  const setArrow = usePopupArrow(tooltip)
  return renderPart(
    'span',
    popupState(tooltip),
    {
      ...stateAttributes({ side: tooltip.side, align: tooltip.align }),
      ref: setArrow,
      style: { position: 'absolute', pointerEvents: 'none', rotate: '45deg' },
      'aria-hidden': true,
    },
    props,
    'tooltip.arrow',
  )
}
