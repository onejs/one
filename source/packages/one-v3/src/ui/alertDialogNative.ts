import { isValidElement, type ReactElement, type ReactNode } from 'react'
import { textOf, type PartProps } from './parts'
import type { ChangeDetails } from './primitives/changeDetails'

export type AlertDialogOpenChangeReason =
  | 'trigger-press'
  | 'close-press'
  | 'outside-press'
export type AlertDialogChangeDetails = ChangeDetails<AlertDialogOpenChangeReason>
export type AlertDialogState = { open: boolean }

type NativeAction = { id: string; label: string; role?: 'cancel' | 'destructive' }
type Content = {
  title: string
  message: string
  actions: NativeAction[]
  presses: Map<string, (() => void) | undefined>
}

export function readAlertContent(children: ReactNode) {
  const content: Content = { title: '', message: '', actions: [], presses: new Map() }
  collect(children, content)
  return content
}

function collect(node: ReactNode, into: Content) {
  if (Array.isArray(node)) {
    for (const child of node) collect(child, into)
    return
  }
  if (!isValidElement<{ children?: ReactNode }>(node)) return
  if (is(node, Title)) into.title = textOf(node.props.children).trim()
  else if (is(node, Description)) into.message = textOf(node.props.children).trim()
  else if (is(node, Close)) {
    const id = `close-${into.actions.length}`
    const { destructive, cancel, children, render, onClick } = node.props
    into.actions.push({
      id,
      label: textOf(children ?? (isValidElement(render) ? render : undefined)).trim(),
      role: cancel ? 'cancel' : destructive ? 'destructive' : undefined,
    })
    into.presses.set(id, onClick)
  } else collect(node.props.children, into)
}

function is<Props>(
  element: ReactElement,
  part: (props: Props) => ReactNode,
): element is ReactElement<Props> {
  return element.type === part
}

// read by Root; the system draws the alert
export function Viewport(_: PartProps<AlertDialogState>) {
  return null
}

export function Backdrop(_: PartProps<AlertDialogState> & { forceRender?: boolean }) {
  return null
}

export function Popup(_: PartProps<AlertDialogState>) {
  return null
}

export function Title(_: PartProps<AlertDialogState>) {
  return null
}

export function Description(_: PartProps<AlertDialogState>) {
  return null
}

// `cancel` and `destructive` are the button's role in the alert. the system
// button's press is no DOM event, so `onClick` takes none.
export type CloseProps = Omit<PartProps<AlertDialogState>, 'onClick'> & {
  onClick?: () => void
  destructive?: boolean
  cancel?: boolean
}

export function Close(_: CloseProps) {
  return null
}
