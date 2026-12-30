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
  useSyncExternalStore,
  type KeyboardEvent,
  type MouseEvent,
  type ReactNode,
  type Ref,
} from 'react'
import { renderPart, stateAttributes, type PartProps } from './parts'
import { changeDetails, type ChangeDetails } from './primitives/changeDetails'
import { usePopoverAnchor, type PopoverAnchor } from './primitives/popoverAnchor'
import {
  PopupHandle,
  storeOf,
  useSharedTrigger,
  type PopupRootEvents,
  type PopupStore,
} from './primitives/popupHandle'
import type { PopupAlign, PopupPresentation, PopupSide } from './primitives/popover'

export type { PopoverAnchor } from './primitives/popoverAnchor'

export type PopoverOpenChangeReason =
  | 'trigger-press'
  | 'outside-press'
  | 'escape-key'
  | 'close-press'
  | 'imperative-action'
export type PopoverOpenChangeDetails = ChangeDetails<PopoverOpenChangeReason>
export type PopoverActions = { close: () => void }
export type PopoverSide = PopupSide
export type PopoverAlign = PopupAlign
export type PopoverPresentation = PopupPresentation

type RootEvents = PopupRootEvents & {
  press: (id: string, event: MouseEvent<HTMLElement>) => void
}

export class Handle<Payload> extends PopupHandle<Payload, RootEvents> {}

export function createHandle<Payload>() {
  return new Handle<Payload>()
}

type PopoverContextValue = {
  store: PopupStore<unknown, RootEvents>
  open: boolean
  popupId: string
  titleId: string
  descriptionId: string
  labelled: boolean
  described: boolean
  setLabelled: (labelled: boolean) => void
  setDescribed: (described: boolean) => void
  close: (reason: PopoverOpenChangeReason) => void
  outsidePress: (event: { preventDefault: () => void }) => void
  markEscape: () => void
  popupRef: Ref<HTMLElement>
}

const PopoverContext = createContext<PopoverContextValue | null>(null)

function usePopover() {
  const context = use(PopoverContext)
  if (!context) throw new Error('Popover parts must be inside Popover.Root')
  return context
}

export type PopoverRootProps<Payload> = {
  handle?: Handle<Payload>
  open?: boolean
  anchor?: PopoverAnchor | null
  // the web's; UIKit and AppKit present and focus the popover themselves
  disableFocus?: boolean
  presentation?: PopoverPresentation
  onOpenChange?: (open: boolean, details: PopoverOpenChangeDetails) => void
  onOpenChangeComplete?: (open: boolean) => void
  actionsRef?: Ref<PopoverActions>
  children?: ReactNode | ((state: { payload: Payload | undefined }) => ReactNode)
}

export function Root<Payload>({
  handle: rootHandle,
  open: controlledOpen,
  anchor,
  disableFocus: _disableFocus,
  presentation: _presentation,
  onOpenChange,
  onOpenChangeComplete,
  actionsRef,
  children,
}: PopoverRootProps<Payload>) {
  const id = useId()
  const [ownHandle] = useState(() => new Handle<Payload>())
  const store = storeOf(rootHandle ?? ownHandle)
  const snapshot = useSyncExternalStore(store.subscribe, store.get, store.get)
  const [internalOpen, setOpen] = useState(false)
  const open = controlledOpen ?? internalOpen
  const [labelled, setLabelled] = useState(false)
  const [described, setDescribed] = useState(false)
  const [popup, setPopup] = useState<HTMLElement | null>(null)
  const placement = usePopoverAnchor(anchor)
  const { resolve } = placement
  const popupId = `${id}popup`
  const escapePending = useRef(false)
  const completedOpen = useRef(open)
  const activeTriggerId = snapshot.activeId
  const request = useCallback(
    (next: boolean, reason: PopoverOpenChangeReason, event?: Event) => {
      if (next === open) return false
      const details = changeDetails(reason, event)
      onOpenChange?.(next, details)
      if (!details.canceled && controlledOpen === undefined) setOpen(next)
      return !details.canceled
    },
    [open, controlledOpen, onOpenChange],
  )
  const close = useCallback(
    (reason: PopoverOpenChangeReason) => request(false, reason),
    [request],
  )
  useImperativeHandle(actionsRef, () => ({ close: () => close('imperative-action') }), [
    close,
  ])
  useLayoutEffect(() => {
    store.set({ open, popupId })
  }, [store, open, popupId])
  useEffect(() => {
    if (completedOpen.current === open) return
    completedOpen.current = open
    onOpenChangeComplete?.(open)
  }, [open, onOpenChangeComplete])
  useLayoutEffect(() => {
    if (!popup) return
    if (!open) {
      if (popup.matches(':popover-open')) popup.hidePopover()
      return
    }
    if (popup.matches(':popover-open')) popup.hidePopover()
    const frame = requestAnimationFrame(() => {
      if (!popup.isConnected || popup.matches(':popover-open')) return
      const active = store.snapshot.activeId
      const trigger =
        active === undefined ? undefined : store.triggers.get(active)?.element
      popup.showPopover({ source: resolve() ?? trigger ?? undefined })
    })
    return () => cancelAnimationFrame(frame)
  }, [open, activeTriggerId, popup, store, resolve])
  const activate = useCallback(
    (triggerId: string) => {
      const entry = store.triggers.get(triggerId)
      if (entry) store.set({ activeId: triggerId, payload: entry.payload })
    },
    [store],
  )
  useLayoutEffect(
    () =>
      store.attach({
        press: (triggerId, event) => {
          if (open && store.snapshot.activeId !== triggerId) {
            activate(triggerId)
            return
          }
          if (request(!open, 'trigger-press', event.nativeEvent) && !open)
            activate(triggerId)
        },
        open: (triggerId) => {
          if (open && store.snapshot.activeId !== triggerId) {
            activate(triggerId)
            return
          }
          if (request(true, 'imperative-action')) activate(triggerId)
        },
        close: () => close('imperative-action'),
      }),
    [store, open, request, activate, close],
  )
  const value = useMemo<PopoverContextValue>(
    () => ({
      store,
      open,
      popupId,
      titleId: `${id}title`,
      descriptionId: `${id}description`,
      labelled,
      described,
      setLabelled,
      setDescribed,
      close,
      outsidePress: (event) => {
        event.preventDefault()
        const reason: PopoverOpenChangeReason = escapePending.current
          ? 'escape-key'
          : 'outside-press'
        escapePending.current = false
        close(reason)
      },
      markEscape: () => {
        escapePending.current = true
        queueMicrotask(() => {
          escapePending.current = false
        })
      },
      popupRef: setPopup,
    }),
    [store, open, popupId, id, labelled, described, close],
  )
  return (
    <PopoverContext value={value}>
      {placement.node}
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
  openOnHover: _openOnHover,
  delay: _delay,
  closeDelay: _closeDelay,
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
  const { snapshot, open, setElement } = useSharedTrigger(store, id, payload)
  return renderPart(
    'button',
    { open, disabled },
    {
      ...stateAttributes({ popupOpen: open, disabled }),
      ref: setElement,
      id,
      type: 'button',
      disabled,
      'aria-haspopup': 'dialog',
      'aria-expanded': open,
      'aria-controls': snapshot.popupId,
      onClick: (event: MouseEvent<HTMLElement>) => store.root?.press(id, event),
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

export function Popup({
  side: _side,
  align: _align,
  sideOffset: _sideOffset,
  alignOffset: _alignOffset,
  collisionPadding: _collisionPadding,
  ...props
}: PartProps<PopupState> & {
  side?: PopoverSide
  align?: PopoverAlign
  sideOffset?: number
  alignOffset?: number
  collisionPadding?: number
}) {
  const popover = usePopover()
  const state: PopupState = { open: popover.open, side: undefined, align: undefined }
  return renderPart(
    'div',
    state,
    {
      ...stateAttributes({ open: popover.open, closed: !popover.open }),
      ref: popover.popupRef,
      id: popover.popupId,
      popover: 'auto',
      role: 'dialog',
      'aria-labelledby': popover.labelled ? popover.titleId : undefined,
      'aria-describedby': popover.described ? popover.descriptionId : undefined,
      // react's types keep cancel to dialogs
      ...{ onCancel: popover.outsidePress },
      onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
        if (event.key === 'Escape') popover.markEscape()
      },
    },
    props,
    'popover.popup',
  )
}

export type PopoverViewportState = {
  activationDirection: string | undefined
  transitioning: boolean
  instant: boolean
}

// the system presents one trigger's content at a time, so nothing moves between them
export function Viewport({
  children,
  ...props
}: PartProps<PopoverViewportState> & { children?: ReactNode }) {
  return renderPart(
    'div',
    { activationDirection: undefined, transitioning: false, instant: false },
    { children },
    props,
  )
}

// the system draws the popover's arrow
export function Arrow(_: PartProps<PopupState>) {
  return null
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
    { type: 'button', onClick: () => popover.close('close-press') },
    props,
    'popover.close',
  )
}
