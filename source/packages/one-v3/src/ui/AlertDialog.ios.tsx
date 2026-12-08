import { NativeSystemDialog } from '@one/runtime/ios/native-swift-ui'
import {
  cloneElement,
  createContext,
  isValidElement,
  use,
  useCallback,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ComponentProps,
  type ReactElement,
  type ReactNode,
} from 'react'
import { useControlled } from '../platform/controlled'
import {
  readAlertContent,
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

// ios: the system alert or action sheet draws the parts from data:
// Title is its title, Description its message and each Close a button. the
// parts must appear as elements under Root, never inside another component,
// since a component of the app's cannot be read without rendering. a button
// press closes it, a tap outside closes an action sheet, and the system
// reports no completed transition. an action sheet points at its Trigger, so
// the system dialog hangs on the Trigger when there is one.

type AlertDialogContextValue = {
  open: boolean
  requestOpen: () => void
  native: ReactElement
  setAnchored: (anchored: boolean) => void
}

const AlertDialogContext = createContext<AlertDialogContextValue | null>(null)

function SystemDialog({
  open,
  onIsPresentedChange,
  revision,
  content,
  onAction,
  anchored,
  presentation,
}: {
  open: boolean
  onIsPresentedChange: (open: boolean) => void
  revision: number
  content: ReturnType<typeof readAlertContent>
  onAction: (id: string) => void
  anchored: boolean
  presentation: 'card' | 'sheet'
}) {
  const controlled = useControlled<{
    value: boolean
    eventCount: number
    revision: number
  }>(({ value }) => onIsPresentedChange(value), revision)
  if (!content.actions.length)
    throw new Error(
      presentation === 'sheet'
        ? 'ConfirmationDialog must have at least one action'
        : 'Alert must have at least one action',
    )
  return (
    <NativeSystemDialog
      value={open}
      title={content.title}
      message={content.message}
      actions={content.actions}
      asSheet={presentation === 'sheet'}
      revision={revision}
      acknowledgedEvent={controlled.acknowledgedEvent}
      style={anchored ? ANCHOR : UNANCHORED}
      onSystemDialogChange={({
        nativeEvent,
      }: {
        nativeEvent: { value: boolean; eventCount: number; revision: number }
      }) => controlled.onNativeChange(nativeEvent)}
      onSystemDialogAction={({ nativeEvent }: { nativeEvent: { id: string } }) =>
        onAction(nativeEvent.id)
      }
    />
  )
}

export function Root({
  open,
  onOpenChange,
  presentation = 'card',
  children,
}: {
  open: boolean
  onOpenChange?: (open: boolean, details: AlertDialogChangeDetails) => void
  presentation?: 'card' | 'sheet'
  children: ReactNode
}) {
  // a canceled close re-presents: a new revision makes the native side take
  // isPresented from React again instead of from its own dismissal
  const [revision, setRevision] = useState(0)
  const [anchored, setAnchored] = useState(false)
  const latest = useRef({ open, onOpenChange })
  // the system reports a button's action before the dismissal it causes
  const pressed = useRef(false)
  useLayoutEffect(() => {
    latest.current = { open, onOpenChange }
  })
  const content = useMemo(() => readAlertContent(children), [children])
  const onIsPresentedChange = useCallback((presented: boolean) => {
    if (presented || !latest.current.open) return
    const details = changeDetails<AlertDialogOpenChangeReason>(
      pressed.current ? 'close-press' : 'outside-press',
    )
    pressed.current = false
    latest.current.onOpenChange?.(false, details)
    if (details.canceled) setRevision((current) => current + 1)
  }, [])
  const requestOpen = useCallback(() => {
    latest.current.onOpenChange?.(true, changeDetails('trigger-press'))
  }, [])
  const onAction = useCallback(
    (id: string) => {
      pressed.current = true
      content.presses.get(id)?.()
    },
    [content],
  )
  const native = useMemo(
    () => (
      <SystemDialog
        open={open}
        onIsPresentedChange={onIsPresentedChange}
        revision={revision}
        content={content}
        onAction={onAction}
        anchored={anchored}
        presentation={presentation}
      />
    ),
    [open, onIsPresentedChange, revision, content, onAction, anchored, presentation],
  )
  const value = useMemo(
    () => ({ open, requestOpen, native, setAnchored }),
    [open, requestOpen, native],
  )
  return (
    <AlertDialogContext value={value}>
      {children}
      {anchored ? null : native}
    </AlertDialogContext>
  )
}

// the host only presents a UIAlertController in its own window, so it never takes a touch
const UNANCHORED: ComponentProps<typeof NativeSystemDialog>['style'] = {
  position: 'absolute',
  top: 0,
  left: 0,
  width: 0,
  height: 0,
  pointerEvents: 'none',
}

const ANCHOR: ComponentProps<typeof NativeSystemDialog>['style'] = {
  position: 'absolute',
  top: 0,
  left: 0,
  width: '100%',
  height: '100%',
  pointerEvents: 'none',
}

export function Trigger({ render, children, ...props }: PartProps<AlertDialogState>) {
  const dialog = use(AlertDialogContext)
  if (!dialog) throw new Error('AlertDialog.Trigger must be inside AlertDialog.Root')
  const { setAnchored } = dialog
  useLayoutEffect(() => {
    setAnchored(true)
    return () => setAnchored(false)
  }, [setAnchored])
  const anchored = (content: ReactNode) => (
    <>
      {content}
      {dialog.native}
    </>
  )
  return renderPart(
    'button',
    { open: dialog.open },
    {
      type: 'button',
      'aria-haspopup': 'dialog',
      'aria-expanded': dialog.open,
      style: { position: 'relative' },
      onClick: dialog.requestOpen,
    },
    {
      ...props,
      children: anchored(children),
      render: isValidElement<{ children?: ReactNode }>(render)
        ? cloneElement(render, { children: anchored(render.props.children) })
        : render,
    },
  )
}
