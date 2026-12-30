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
  type MouseEvent,
  type PointerEvent,
  type ReactNode,
  type Ref,
} from 'react'
import { renderPart, stateAttributes, useMergedRefs, type PartProps } from './parts'
import { PopupSheet } from './popupSheet'
import { type ChangeDetails } from './primitives/changeDetails'
import { useFlag } from './primitives/flag'
import { focusTarget } from './primitives/focus'
import { trackHoverBridge } from './primitives/hoverBridge'
import {
  placementStyle,
  popupStateAttributes,
  usePopoverEngine,
  useSheetPresentation,
  type PopoverEngine,
  type PopupAlign,
  type PopupPresentation,
  type PopupSide,
} from './primitives/popover'
import { usePopoverAnchor, type PopoverAnchor } from './primitives/popoverAnchor'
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

// web: a popovertarget button opens the engine's non-modal dialog. focus moves to
// the first tabbable inside, or the popup after a touch (Base UI's default, which
// keeps the virtual keyboard closed); a hover open leaves focus where it is. many
// triggers may share the one popup, which glides between them as a Tooltip does

export type PopoverOpenChangeReason =
  | 'trigger-press'
  | 'trigger-hover'
  | 'outside-press'
  | 'escape-key'
  | 'close-press'
  | 'imperative-action'
export type PopoverOpenChangeDetails = ChangeDetails<PopoverOpenChangeReason>
export type PopoverActions = { close: () => void }
export type PopoverSide = PopupSide
export type PopoverAlign = PopupAlign
export type PopoverPresentation = PopupPresentation
export type { PopoverAnchor } from './primitives/popoverAnchor'

type Reason = PopoverOpenChangeReason

// Base UI's defaults: a resting mouse opens after 300ms, a leave closes at once,
// and a press within 500ms of a hover opening it keeps it open
const OPEN_DELAY = 300
const PATIENT_CLICK_THRESHOLD = 500

type HoverOptions = { openOnHover: boolean; delay: number; closeDelay: number }

type RootEvents = {
  enter: (id: string, event: PointerEvent<HTMLElement>, own: HoverOptions) => void
  rest: (id: string, event: PointerEvent<HTMLElement>, own: HoverOptions) => void
  leave: (event: PointerEvent<HTMLElement>, own: HoverOptions) => void
  press: (id: string, event: MouseEvent<HTMLElement>) => void
  touch: (touch: boolean) => void
  open: (id: string) => void
  close: () => void
}

export class Handle<Payload> extends PopupHandle<Payload, RootEvents> {}

export function createHandle<Payload>() {
  return new Handle<Payload>()
}

type PopoverContextValue = PopoverEngine<Reason> &
  Omit<SharedPopup<unknown, RootEvents>, 'store' | 'snapshot' | 'moveTo'> & {
    store: PopupStore<unknown, RootEvents>
    activeId: string | undefined
    titleId: string
    descriptionId: string
    labelled: boolean
    described: boolean
    setLabelled: (labelled: boolean) => void
    setDescribed: (described: boolean) => void
    hold: () => void
    leave: (event: PointerEvent<HTMLElement>) => void
  }

const PopoverContext = createContext<PopoverContextValue | null>(null)

// track original inline anchor-name per element so detaching the last owner
// restores an explicit inline declaration (including `anchor-name: none`) while
// concurrent popovers on the same anchor never clobber one another.
const anchorOwners = new WeakMap<HTMLElement, { base: string; owners: Set<string> }>()

function stripOwnerName(value: string, owner: string): string {
  const trimmed = value.trim()
  if (!trimmed || trimmed === owner) return ''
  if (trimmed === 'none') return 'none'
  return trimmed
    .split(',')
    .map((name) => name.trim())
    .filter((name) => name && name !== owner)
    .join(', ')
}

function writeAnchorNames(element: HTMLElement, base: string, owners: Set<string>) {
  const baseNames = base
    .split(',')
    .map((name) => name.trim())
    .filter((name) => name && name !== 'none' && !owners.has(name))
  element.style.setProperty('anchor-name', [...baseNames, ...owners].join(', '))
}

function usePopover() {
  const context = use(PopoverContext)
  if (!context) throw new Error('Popover parts must be inside Popover.Root')
  return context
}

export type PopoverRootProps<Payload> = {
  handle?: Handle<Payload>
  open?: boolean
  anchor?: PopoverAnchor | null
  disableFocus?: boolean
  // web: 'sheet' presents the popup in a bottom sheet, and 'adaptive' does below
  // 600px wide, as an adaptive Dialog does
  presentation?: PopoverPresentation
  onOpenChange?: (open: boolean, details: PopoverOpenChangeDetails) => void
  onOpenChangeComplete?: (open: boolean) => void
  actionsRef?: Ref<PopoverActions>
  children?: ReactNode | ((state: { payload: Payload | undefined }) => ReactNode)
}

export function Root<Payload>({
  handle,
  open,
  anchor,
  disableFocus = false,
  presentation,
  onOpenChange,
  onOpenChangeComplete,
  actionsRef,
  children,
}: PopoverRootProps<Payload>) {
  const sheet = useSheetPresentation(presentation)
  const id = useId()
  const [labelled, setLabelled] = useState(false)
  const [described, setDescribed] = useState(false)
  const popupElement = useRef<HTMLElement | null>(null)
  const method = useRef<{ by: 'press' | 'touch' | 'hover'; at: number }>({
    by: 'press',
    at: 0,
  })
  const touched = useRef(false)
  const hoverCloseDelay = useRef(0)
  const pending = useRef<{
    timeout?: ReturnType<typeof setTimeout>
    frame?: number
    opening?: string
    stopBridge?: () => void
  }>({})
  const engine = usePopoverEngine<Reason>({
    open,
    openReason: 'trigger-press',
    dismissReason: 'outside-press',
    onOpenChange,
    onOpenChangeComplete,
    returnFocus: !disableFocus,
    sheet,
    focusOnOpen: (element) => {
      const { by } = method.current
      if (disableFocus || by === 'hover') return
      const target = by === 'touch' ? element : (focusTarget(element) ?? element)
      target.focus({ preventScroll: true })
    },
  })
  const { show, close, setPending, triggerRef, setReturnFocus, anchorName, place } =
    engine
  const popupRef = useMergedRefs(engine.popupRef, popupElement)
  const { resolve, node: anchorNode } = usePopoverAnchor(anchor)
  const shared = useSharedPopup({
    handle,
    engine,
    popupElement,
    disabled: false,
    placementAnchor: anchor == null ? undefined : resolve,
  })
  const { store, snapshot, moveTo } = shared

  useLayoutEffect(() => {
    const element = resolve()
    if (!element) return
    let entry = anchorOwners.get(element)
    if (!entry) {
      entry = {
        base: stripOwnerName(element.style.getPropertyValue('anchor-name'), anchorName),
        owners: new Set(),
      }
      anchorOwners.set(element, entry)
    }
    entry.owners.add(anchorName)
    writeAnchorNames(element, entry.base, entry.owners)
    triggerRef.current = element
    place()
    return () => {
      const current = anchorOwners.get(element)
      if (current) {
        current.owners.delete(anchorName)
        if (current.owners.size === 0) {
          anchorOwners.delete(element)
          if (current.base) element.style.setProperty('anchor-name', current.base)
          else element.style.removeProperty('anchor-name')
        } else {
          writeAnchorNames(element, current.base, current.owners)
        }
      }
      if (triggerRef.current === element) triggerRef.current = null
    }
  }, [anchor, resolve, anchorName, snapshot.anchorName, place, triggerRef])

  const cancel = useCallback(() => {
    const { timeout, frame, stopBridge } = pending.current
    clearTimeout(timeout)
    if (frame !== undefined) cancelAnimationFrame(frame)
    stopBridge?.()
    pending.current = {}
  }, [])

  const { value, events } = useMemo(() => {
    const shown = () => Boolean(popupElement.current?.matches(':popover-open'))
    const openByHover = (
      id: string,
      event: PointerEvent<HTMLElement>,
      own: HoverOptions,
    ) => {
      cancel()
      method.current = { by: 'hover', at: performance.now() }
      hoverCloseDelay.current = own.closeDelay
      moveTo(id, () => show('trigger-hover', event))
    }
    // what a hover opened closes once the pointer leaves the trigger and the
    // popup, crossing the gap between them; a close with no delay waits a frame,
    // so a pointer crossing straight onto another trigger moves the popup there
    const leave = (event: PointerEvent<HTMLElement>, closeDelay: number) => {
      const popup = popupElement.current
      clearTimeout(pending.current.timeout)
      pending.current.opening = undefined
      if (!popup || !shown() || method.current.by !== 'hover') return
      cancel()
      const closeLater = () => {
        const run = () => close('trigger-hover', event)
        if (closeDelay > 0) pending.current.timeout = setTimeout(run, closeDelay)
        else pending.current.frame = requestAnimationFrame(run)
      }
      pending.current.stopBridge = trackHoverBridge(
        [triggerRef.current, popup],
        event,
        closeLater,
      )
    }
    const events: RootEvents = {
      enter: (id, event, own) => {
        if (engine.sheet) return
        // a popover a press opened follows the pointer to the handle's other triggers
        // and stays a pressed one, so leaving them does not close it
        if (!own.openOnHover) {
          if (
            shown() &&
            method.current.by !== 'hover' &&
            store.snapshot.activeId !== id
          ) {
            cancel()
            moveTo(id, () => show('trigger-hover', event))
          }
          return
        }
        if (shown()) {
          cancel()
          if (store.snapshot.activeId !== id) openByHover(id, event, own)
          return
        }
        cancel()
        pending.current.opening = id
        pending.current.timeout = setTimeout(() => openByHover(id, event, own), own.delay)
      },
      // the delay counts from where the mouse comes to rest
      rest: (id, event, own) => {
        if (pending.current.opening !== id || engine.sheet) return
        if (event.movementX ** 2 + event.movementY ** 2 < 2) return
        clearTimeout(pending.current.timeout)
        pending.current.timeout = setTimeout(() => openByHover(id, event, own), own.delay)
      },
      leave: (event, own) => leave(event, own.closeDelay),
      press: (id, event) => {
        cancel()
        const by = touched.current ? 'touch' : 'press'
        // only a <button> invokes its popovertarget, so a rendered span or div
        // opens and closes the popup itself
        const invoker = event.currentTarget instanceof HTMLButtonElement
        // a sheet has no popover for the trigger to toggle
        if (engine.sheet) {
          method.current = { by, at: 0 }
          store.set({ activeId: id, payload: store.triggers.get(id)?.payload })
          show('trigger-press', event)
          return
        }
        if (!shown()) {
          // the browser opens it from the button's popovertarget
          method.current = { by, at: 0 }
          if (resolve() || !invoker) {
            event.preventDefault()
            setReturnFocus(store.triggers.get(id)?.element ?? null)
            moveTo(id, () => show('trigger-press', event))
            return
          }
          moveTo(id, () => {})
          setPending('trigger-press', event)
          return
        }
        const { at } = method.current
        const patient = performance.now() - at >= PATIENT_CLICK_THRESHOLD
        if (store.snapshot.activeId !== id) {
          event.preventDefault()
          method.current = { by, at: 0 }
          moveTo(id, () => {})
        } else if (method.current.by === 'hover' && !patient) {
          event.preventDefault()
          method.current = { by, at: 0 }
        } else if (invoker) setPending('trigger-press', event)
        else close('trigger-press', event)
      },
      touch: (touch) => {
        touched.current = touch
      },
      open: (id) => {
        cancel()
        method.current = { by: 'press', at: 0 }
        moveTo(id, () => show('imperative-action', undefined))
      },
      close: () => {
        cancel()
        close('imperative-action', undefined)
      },
    }
    const value: PopoverContextValue = {
      ...engine,
      popupRef,
      store,
      activeId: snapshot.activeId,
      previous: shared.previous,
      registerViewport: shared.registerViewport,
      popupElement,
      titleId: `${id}title`,
      descriptionId: `${id}description`,
      labelled,
      described,
      setLabelled,
      setDescribed,
      hold: () => {
        if (method.current.by === 'hover') cancel()
      },
      leave: (event) => leave(event, hoverCloseDelay.current),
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
    cancel,
    show,
    close,
    setPending,
    resolve,
    setReturnFocus,
    triggerRef,
    id,
    labelled,
    described,
  ])
  useLayoutEffect(() => store.attach(events), [store, events])
  useImperativeHandle(actionsRef, () => ({ close: events.close }), [events])
  useEffect(() => cancel, [cancel])
  useEffect(() => {
    if (!engine.open) return cancel()
    // capture, since focus may be outside the popup or in a field that stops its
    // keys. a popup or tooltip open inside this one takes the Escape instead
    const onKey = (event: KeyboardEvent) => {
      if (
        event.key === 'Escape' &&
        !popupElement.current?.querySelector(':popover-open, dialog[open]')
      )
        setPending('escape-key', event)
    }
    window.addEventListener('keydown', onKey, true)
    return () => window.removeEventListener('keydown', onKey, true)
  }, [engine.open, cancel, setPending])

  return (
    <PopoverContext value={value}>
      {anchorNode}
      {typeof children === 'function'
        ? children({ payload: snapshot.payload })
        : children}
    </PopoverContext>
  )
}

export type TriggerState = { open: boolean; disabled: boolean }

export type PopoverTriggerProps<Payload> = PartProps<TriggerState> & {
  handle?: Handle<Payload>
  payload?: Payload
  openOnHover?: boolean
  delay?: number
  closeDelay?: number
}

export function Trigger<Payload>({
  handle,
  payload,
  openOnHover = false,
  delay = OPEN_DELAY,
  closeDelay = 0,
  disabled = false,
  id: ownId,
  ...props
}: PopoverTriggerProps<Payload>) {
  const context = use(PopoverContext)
  const store = handle ? storeOf(handle) : context?.store
  if (!store)
    throw new Error('Popover.Trigger must be inside Popover.Root or have a handle')
  const generatedId = useId()
  const id = ownId ?? generatedId
  const { snapshot, active, open, setElement } = useSharedTrigger(store, id, payload)
  const own = { openOnHover, delay, closeDelay }
  const hover = !disabled && openOnHover
  const pressedOpen = useFlag()
  return renderPart(
    'button',
    { open, disabled },
    {
      ...stateAttributes({ popupOpen: open, disabled }),
      ref: setElement,
      id,
      type: 'button',
      popoverTarget: disabled ? undefined : snapshot.popupId,
      disabled,
      'aria-haspopup': 'dialog',
      'aria-expanded': open,
      'aria-controls': snapshot.popupId,
      style: { anchorName: active ? snapshot.anchorName : undefined },
      onPointerEnter: (event: PointerEvent<HTMLElement>) => {
        if (!disabled && event.pointerType === 'mouse') store.root?.enter(id, event, own)
      },
      onPointerMove: (event: PointerEvent<HTMLElement>) => {
        if (hover && event.pointerType === 'mouse') store.root?.rest(id, event, own)
      },
      onPointerLeave: (event: PointerEvent<HTMLElement>) => {
        if (hover && event.pointerType === 'mouse') store.root?.leave(event, own)
      },
      onPointerDown: (event: PointerEvent<HTMLElement>) => {
        pressedOpen.set(open)
        store.root?.touch(event.pointerType === 'touch')
      },
      onKeyDown: () => store.root?.touch(false),
      onClick: (event: MouseEvent<HTMLElement>) => {
        // a trigger drawn as a link follows it, so only hovering opens its popup
        if (event.currentTarget.hasAttribute('href')) {
          store.root?.close()
          return
        }
        // WebKit light-dismisses before click even on a <button popovertarget>; don't reopen
        if (pressedOpen.take() && !open) {
          event.preventDefault()
          return
        }
        store.root?.press(id, event)
      },
    },
    props,
    'popover.trigger',
  )
}

export type PopupState = {
  open: boolean
  side: PopoverSide | undefined
  align: PopoverAlign | undefined
}

function popupState(popover: PopoverContextValue): PopupState {
  return { open: popover.open, side: popover.side, align: popover.align }
}

export function Popup({
  id,
  side = 'bottom',
  align = 'center',
  sideOffset,
  alignOffset,
  collisionPadding,
  flip,
  ...props
}: PartProps<PopupState> & {
  side?: PopoverSide
  align?: PopoverAlign
  sideOffset?: number
  alignOffset?: number
  collisionPadding?: number
  flip?: boolean
}) {
  const popover = usePopover()
  const { setPopupId } = popover
  useLayoutEffect(() => setPopupId(id), [id, setPopupId])
  const own = {
    ref: popover.popupRef,
    id: id ?? popover.popupId,
    role: 'dialog',
    tabIndex: -1,
    'aria-labelledby': popover.labelled ? popover.titleId : undefined,
    'aria-describedby': popover.described ? popover.descriptionId : undefined,
  }
  if (popover.sheet)
    return (
      <PopupSheet
        engine={popover}
        dismiss={{ 'outside-press': 'outside-press', 'escape-key': 'escape-key' }}
      >
        {renderPart(
          'div',
          popupState(popover),
          {
            ...stateAttributes({ open: popover.open, presentation: 'sheet' }),
            ...own,
          },
          props,
          'popover.popup',
        )}
      </PopupSheet>
    )
  return renderPart(
    'div',
    popupState(popover),
    {
      ...stateAttributes(popupStateAttributes(popover)),
      ...own,
      popover: 'auto',
      style: placementStyle(popover.anchorName, {
        side,
        align,
        sideOffset,
        alignOffset,
        collisionPadding,
        flip,
      }),
      onPointerEnter: popover.hold,
      onPointerLeave: popover.leave,
    },
    props,
    'popover.popup',
  )
}

export type PopoverViewportState = ViewportState

export function Viewport(
  props: PartProps<PopoverViewportState> & { children?: ReactNode },
) {
  const popover = usePopover()
  return useViewport({ ...popover, instant: false }, props)
}

export function Arrow(props: PartProps<PopupState>) {
  const popover = usePopover()
  const setArrow = usePopupArrow(popover)
  // a sheet points at nothing
  if (popover.sheet) return null
  return renderPart(
    'span',
    popupState(popover),
    {
      ...stateAttributes({ side: popover.side, align: popover.align }),
      ref: setArrow,
      style: { position: 'absolute', pointerEvents: 'none', rotate: '45deg' },
      'aria-hidden': true,
    },
    props,
    'popover.arrow',
  )
}

export function Title(props: PartProps<object>) {
  const popover = usePopover()
  const { setLabelled } = popover
  useLayoutEffect(() => {
    setLabelled(true)
    return () => setLabelled(false)
  }, [setLabelled])
  return renderPart('h2', {}, { id: popover.titleId }, props, 'popover.title')
}

export function Description(props: PartProps<object>) {
  const popover = usePopover()
  const { setDescribed } = popover
  useLayoutEffect(() => {
    setDescribed(true)
    return () => setDescribed(false)
  }, [setDescribed])
  return renderPart('p', {}, { id: popover.descriptionId }, props, 'popover.description')
}

export function Close(props: PartProps<object>) {
  const popover = usePopover()
  return renderPart(
    'button',
    {},
    {
      type: 'button',
      onClick: (event) => popover.close('close-press', event),
    },
    props,
    'popover.close',
  )
}
