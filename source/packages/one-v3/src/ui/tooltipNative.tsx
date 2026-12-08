import { sendNativeContainer } from '@one/runtime/ios/container-events'
import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { PeachInstance } from '@one/runtime/web/react-client'
import {
  createContext,
  use,
  useCallback,
  useId,
  useLayoutEffect,
  useRef,
  useState,
  useSyncExternalStore,
  type ReactNode,
} from 'react'
import { renderPart, textOf, useMergedRefs, type PartProps } from './parts'
import {
  outOfView,
  usePartRegistry,
  useRegisteredPart,
  useRegistryValues,
  type PartRegistry,
} from './primitives/nativeParts'
import {
  PopupHandle,
  storeOf,
  useSharedTrigger,
  type PopupRootEvents,
  type PopupStore,
} from './primitives/popupHandle'
import type { PopupAlign, PopupSide } from './primitives/popover'
import type {
  TooltipDelays,
  TooltipProviderProps,
  TooltipRootOwnProps,
} from './tooltipTypes'

export type {
  TooltipActions,
  TooltipOpenChangeDetails,
  TooltipOpenChangeReason,
} from './tooltipTypes'

export type TooltipTriggerState = { open: boolean; disabled: boolean }
export type TooltipPopupState = {
  open: boolean
  instant: boolean
  side: PopupSide | undefined
  align: PopupAlign | undefined
}
export type TooltipViewportState = {
  activationDirection: string | undefined
  transitioning: boolean
  instant: boolean
}

// the hint for a trigger, from the popup rendered for its payload
type RootEvents = PopupRootEvents & { hint: (triggerId: string) => string | undefined }

export class Handle<Payload> extends PopupHandle<Payload, RootEvents> {}

export function createHandle<Payload>() {
  return new Handle<Payload>()
}

export function Provider({ children }: TooltipProviderProps) {
  return children
}

const StoreContext = createContext<PopupStore<unknown, RootEvents> | null>(null)
const HintContext = createContext<PartRegistry<string> | null>(null)
const InsidePayloadHint = createContext(false)

function PayloadHint({
  triggerId,
  onHint,
  children,
}: {
  triggerId: string
  onHint: (triggerId: string, hint: string | undefined) => void
  children: ReactNode
}) {
  const registry = usePartRegistry<string>()
  const hints = useRegistryValues(registry)
  const hint = hints[0] || undefined
  useLayoutEffect(() => {
    onHint(triggerId, hint)
    return () => onHint(triggerId, undefined)
  }, [triggerId, onHint, hint])
  return <HintContext value={registry}>{children}</HintContext>
}

export type TooltipRootProps<Payload> = Omit<TooltipRootOwnProps, 'children'> & {
  handle?: Handle<Payload>
  children?: ReactNode | ((state: { payload: Payload | undefined }) => ReactNode)
}

export function Root<Payload>({
  handle,
  disabled = false,
  children,
}: TooltipRootProps<Payload>) {
  const [ownHandle] = useState(() => new Handle<Payload>())
  const store = storeOf(handle ?? ownHandle)
  const snapshot = useSyncExternalStore(store.subscribe, store.get, store.get)
  const registry = usePartRegistry<string>()
  const hints = useRegistryValues(registry)
  const activeHint = hints[0] || undefined
  const hintsByTrigger = useRef(new Map<string, string>())
  const setTriggerHint = useCallback(
    (triggerId: string, text: string | undefined) => {
      const prev = hintsByTrigger.current.get(triggerId)
      if (prev === text) return
      if (text === undefined) hintsByTrigger.current.delete(triggerId)
      else hintsByTrigger.current.set(triggerId, text)
      store.emit()
    },
    [store],
  )
  const hint = useCallback(
    (triggerId: string) => {
      if (disabled) return undefined
      return triggerId === store.snapshot.activeId
        ? activeHint
        : (hintsByTrigger.current.get(triggerId) ?? activeHint)
    },
    [disabled, store, activeHint],
  )
  const hintRef = useRef(hint)
  const prevState = useRef({ activeHint, disabled })
  useLayoutEffect(() => {
    hintRef.current = hint
    if (
      prevState.current.activeHint !== activeHint ||
      prevState.current.disabled !== disabled
    ) {
      prevState.current = { activeHint, disabled }
      store.set({ disabled })
      store.emit()
    }
  }, [store, hint, activeHint, disabled])
  useLayoutEffect(() => {
    const detach = store.attach({
      open: () => {},
      close: () => {},
      hint: (triggerId) => hintRef.current(triggerId),
    })
    store.set({ disabled })
    store.emit()
    return detach
  }, [store, disabled])
  const content =
    typeof children === 'function' ? children({ payload: snapshot.payload }) : children
  const extraTriggers =
    typeof children === 'function'
      ? [...store.triggers.entries()].filter(([id]) => id !== snapshot.activeId)
      : []
  return (
    <StoreContext value={store}>
      <HintContext value={registry}>{content}</HintContext>
      {typeof children === 'function' && extraTriggers.length > 0 ? (
        <InsidePayloadHint value={true}>
          <div style={outOfView} aria-hidden>
            {extraTriggers.map(([id, entry]) => (
              <PayloadHint key={id} triggerId={id} onHint={setTriggerHint}>
                {children({ payload: entry.payload })}
              </PayloadHint>
            ))}
          </div>
        </InsidePayloadHint>
      ) : null}
    </StoreContext>
  )
}

export type TooltipTriggerProps<Payload> = PartProps<TooltipTriggerState> &
  TooltipDelays & { handle?: Handle<Payload>; payload?: Payload }

export function Trigger<Payload>(props: TooltipTriggerProps<Payload>) {
  if (use(InsidePayloadHint)) return null
  return <TriggerInner {...props} />
}

function TriggerInner<Payload>({
  handle,
  payload,
  delay: _delay,
  closeDelay: _closeDelay,
  restDelay: _restDelay,
  id: ownId,
  ...props
}: TooltipTriggerProps<Payload>) {
  const context = use(StoreContext)
  const store = handle ? storeOf(handle) : context
  if (!store)
    throw new Error('Tooltip.Trigger must be inside Tooltip.Root or have a handle')
  const generatedId = useId()
  const id = ownId ?? generatedId
  const { snapshot, setElement } = useSharedTrigger(store, id, payload)
  useLayoutEffect(() => store.emit(), [store, id, payload])
  const hint = props.disabled ? undefined : store.root?.hint(id)
  const nativeRef = useCallback(
    (target: HTMLElement | null) => {
      if (!(target instanceof PeachInstance) || !hint) return
      // tooltip_record.h
      sendNativeContainer(
        target.node,
        'tooltip',
        new ContainerRecord(ContainerKind.tooltip).string(hint).bytes(),
      )
      return () => {
        if (target.node)
          sendNativeContainer(
            target.node,
            'tooltip',
            new ContainerRecord(ContainerKind.tooltip).string(undefined).bytes(),
          )
      }
    },
    [hint],
  )
  const ref = useMergedRefs(setElement, nativeRef)
  return renderPart(
    'button',
    { open: false, disabled: snapshot.disabled || Boolean(props.disabled) },
    {
      ref,
      id,
      type: 'button',
      'aria-description': hint,
    },
    props,
    'tooltip.trigger',
  )
}

// registers its text as the trigger's native tooltip hint; the system draws it
export function Popup(
  props: PartProps<TooltipPopupState> & {
    side?: PopupSide
    align?: PopupAlign
    sideOffset?: number
    alignOffset?: number
    collisionPadding?: number
  },
) {
  const registry = use(HintContext)
  useRegisteredPart(registry, textOf(props.children).trim(), Object.is)
  return null
}

export function Viewport(_: PartProps<TooltipViewportState> & { children?: ReactNode }) {
  return null
}

export function Arrow(_: PartProps<TooltipPopupState>) {
  return null
}
