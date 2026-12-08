import {
  Backdrop as DialogBackdrop,
  Close as DialogClose,
  Root as DialogRoot,
  useDialogPresentation,
  Viewport as DialogViewport,
  type DialogRootProps,
  type DialogState,
} from './Dialog'
import { type PartProps, type PreventableEvent } from './parts'
import type { MouseEvent } from 'react'

// web: the Dialog engine's modal `dialog` as role="alertdialog". as Base UI's
// alert dialog, an outside press does not dismiss a card; Escape and a Close
// do. a sheet is the action sheet form, which an outside press dismisses, as
// on iOS.

export { Popup, Title, Description, Trigger } from './Dialog'
export type {
  DialogChangeDetails as AlertDialogChangeDetails,
  DialogOpenChangeReason as AlertDialogOpenChangeReason,
  DialogState as AlertDialogState,
} from './Dialog'

export function Root(props: Omit<DialogRootProps, 'snapPoints' | 'inset'>) {
  return <DialogRoot {...props} />
}

export function Viewport(props: PartProps<DialogState>) {
  return <DialogViewport role="alertdialog" {...props} />
}

export function Backdrop({
  onClick,
  ...props
}: PartProps<DialogState> & { forceRender?: boolean }) {
  const card = useDialogPresentation() === 'card'
  return (
    <DialogBackdrop
      {...props}
      onClick={(event: MouseEvent<HTMLElement> & PreventableEvent) => {
        if (card) event.preventOneHandler()
        onClick?.(event)
      }}
    />
  )
}

// `destructive` and `cancel` are the button's role on iOS; the web
// button carries neither
export function Close({
  destructive: _destructive,
  cancel: _cancel,
  ...props
}: PartProps<DialogState> & { destructive?: boolean; cancel?: boolean }) {
  return <DialogClose {...props} />
}
