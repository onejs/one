import { presentationRecord } from '@one/runtime/android/presentation-records'
import { NativeContainer } from '@one/runtime/ios/native-container'
import {
  createContext,
  use,
  useCallback,
  useLayoutEffect,
  useMemo,
  useRef,
  type ReactNode,
} from 'react'
import {
  AlertParts,
  useAlertContent,
  type AlertDialogChangeDetails,
  type AlertDialogOpenChangeReason,
  type AlertDialogState,
} from './alertDialogNative'
import { renderPart, type PartProps } from './parts'
import { changeDetails } from './primitives/changeDetails'

export {
  Backdrop,
  Close,
  Description,
  Popup,
  Title,
  Viewport,
  type AlertDialogChangeDetails,
  type AlertDialogOpenChangeReason,
  type AlertDialogState,
  type CloseProps,
} from './alertDialogNative'

const AlertContext = createContext<{ open: boolean; requestOpen(): void } | null>(null)

export function Root({
  open,
  onOpenChange,
  onOpenChangeComplete,
  presentation = 'card',
  children,
}: {
  open: boolean
  onOpenChange?: (open: boolean, details: AlertDialogChangeDetails) => void
  onOpenChangeComplete?: (open: boolean) => void
  presentation?: 'card' | 'sheet'
  children: ReactNode
}) {
  const controller = useRef<{ send(spec: object): void }>(null)
  const wasOpen = useRef(open)
  const content = useAlertContent()
  const request = useCallback(
    (next: boolean, reason: AlertDialogOpenChangeReason) =>
      onOpenChange?.(next, changeDetails(reason)),
    [onOpenChange],
  )
  const context = useMemo(
    () => ({ open, requestOpen: () => request(true, 'trigger-press') }),
    [open, request],
  )
  useLayoutEffect(() => {
    if (wasOpen.current && !open) onOpenChangeComplete?.(false)
    wasOpen.current = open
    controller.current?.send(
      presentationRecord({
        kind: 'materialAlert',
        open: true,
        title: content.title,
        message: content.message,
        actions: content.actions,
        dismissOutside: presentation === 'sheet',
      }),
    )
  })
  return (
    <AlertContext value={context}>
      <AlertParts value={content.registry}>{children}</AlertParts>
      {open && content.actions.length > 0 && (
        <NativeContainer
          kind="androidDOMPresentation"
          controller={controller}
          pointerEvents="none"
          style={{ position: 'absolute', width: 0, height: 0 }}
          onEvent={({ event, payload }) => {
            if (event === 'shown') {
              onOpenChangeComplete?.(true)
            } else if (event === 'action' && typeof payload.id === 'string') {
              content.presses.get(payload.id)?.()
              request(false, 'close-press')
            } else if (event === 'dismiss') {
              request(false, 'outside-press')
            }
          }}
        />
      )}
    </AlertContext>
  )
}

export function Trigger(props: PartProps<AlertDialogState>) {
  const alert = use(AlertContext)
  if (!alert) throw new Error('AlertDialog.Trigger must be inside AlertDialog.Root')
  return renderPart(
    'button',
    { open: alert.open },
    {
      type: 'button',
      'aria-haspopup': 'dialog',
      'aria-expanded': alert.open,
      onClick: alert.requestOpen,
    },
    props,
  )
}
