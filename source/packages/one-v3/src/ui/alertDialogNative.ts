import { createContext, createElement, isValidElement, use, useMemo } from 'react'
import { textOf, type PartProps } from './parts'
import {
  outOfView,
  usePartRegistry,
  useRegisteredPart,
  useRegistryValues,
  type PartRegistry,
} from './primitives/nativeParts'
import type { ChangeDetails } from './primitives/changeDetails'

export type AlertDialogOpenChangeReason =
  | 'trigger-press'
  | 'close-press'
  | 'outside-press'
export type AlertDialogChangeDetails = ChangeDetails<AlertDialogOpenChangeReason>
export type AlertDialogState = { open: boolean }

type NativeAction = { id: string; label: string; role?: 'cancel' | 'destructive' }
type Part = {
  kind: 'title' | 'message' | 'action'
  label: string
  role?: NativeAction['role']
  onClick?: () => void
}

export const AlertParts = createContext<PartRegistry<Part> | null>(null)

export function useAlertContent() {
  const registry = usePartRegistry<Part>()
  const parts = useRegistryValues(registry)
  return useMemo(() => {
    let title = '',
      message = ''
    const actions: NativeAction[] = []
    const presses = new Map<string, () => void>()
    for (const { kind, label, role, onClick } of parts) {
      if (kind === 'title') title = label
      else if (kind === 'message') message = label
      else {
        const id = 'close-' + actions.length
        actions.push({ id, label, role })
        if (onClick) presses.set(id, onClick)
      }
    }
    return { registry, title, message, actions, presses }
  }, [registry, parts])
}

function usePart(part: Part) {
  useRegisteredPart(
    use(AlertParts),
    part,
    (a, b) =>
      a.kind === b.kind &&
      a.label === b.label &&
      a.role === b.role &&
      a.onClick === b.onClick,
  )
}

export function Viewport({ children }: PartProps<AlertDialogState>) {
  return children
}

export function Backdrop(_: PartProps<AlertDialogState> & { forceRender?: boolean }) {
  return null
}

export function Popup({ children }: PartProps<AlertDialogState>) {
  return createElement('div', { style: outOfView, 'aria-hidden': true }, children)
}

export function Title({ children }: PartProps<AlertDialogState>) {
  usePart({ kind: 'title', label: textOf(children).trim() })
  return null
}

export function Description({ children }: PartProps<AlertDialogState>) {
  usePart({ kind: 'message', label: textOf(children).trim() })
  return null
}

// `cancel` and `destructive` are the button's role in the alert. the system
// button's press is no DOM event, so `onClick` takes none.
export type CloseProps = Omit<PartProps<AlertDialogState>, 'onClick'> & {
  onClick?: () => void
  destructive?: boolean
  cancel?: boolean
}

export function Close({ children, render, cancel, destructive, onClick }: CloseProps) {
  usePart({
    kind: 'action',
    label: textOf(children ?? (isValidElement(render) ? render : undefined)).trim(),
    role: cancel ? 'cancel' : destructive ? 'destructive' : undefined,
    onClick,
  })
  return null
}
