import { createContext, use, useId, useLayoutEffect, type ReactNode } from 'react'
import { renderPart, stateAttributes, type PartProps } from './parts'
import type { ToastStore } from './toastStore'
import type { ToastContentState, ToastObject, ToastPartState } from './toastTypes'

export type RootContextValue = {
  toast: ToastObject
  store: ToastStore
  visibleIndex: number
  expanded: boolean
  setTitleId: (id: string | undefined) => void
  setDescriptionId: (id: string | undefined) => void
}

export const RootContext = createContext<RootContextValue | null>(null)

export function useRoot(part: string) {
  const root = use(RootContext)
  if (!root) throw new Error(`Toast.${part} must be inside Toast.Root`)
  return root
}

// the toast's body, marked `behind` while it is stacked under the front toast
export function Content(props: PartProps<ToastContentState>) {
  const root = useRoot('Content')
  const state = {
    expanded: root.expanded,
    behind: root.visibleIndex > 0 && !root.expanded,
  }
  return renderPart('div', state, stateAttributes(state), props, 'toast.content')
}

function useLabel(set: (id: string | undefined) => void, shown: boolean) {
  const id = useId()
  useLayoutEffect(() => {
    if (!shown) return
    set(id)
    return () => set(undefined)
  }, [set, id, shown])
  return id
}

export function Title({ children, ...props }: PartProps<ToastPartState>) {
  const root = useRoot('Title')
  const text: ReactNode = children ?? root.toast.title
  const shown = text !== undefined && text !== null && text !== false
  const id = useLabel(root.setTitleId, shown)
  if (!shown) return null
  return renderPart(
    'h2',
    { type: root.toast.type },
    { id },
    { ...props, children: text },
    'toast.title',
  )
}

export function Description({ children, ...props }: PartProps<ToastPartState>) {
  const root = useRoot('Description')
  const text: ReactNode = children ?? root.toast.description
  const shown = text !== undefined && text !== null && text !== false
  const id = useLabel(root.setDescriptionId, shown)
  if (!shown) return null
  return renderPart(
    'p',
    { type: root.toast.type },
    { id },
    { ...props, children: text },
    'toast.description',
  )
}

// the toast's `actionProps` button
export function Action({ children, ...props }: PartProps<ToastPartState>) {
  const root = useRoot('Action')
  const { children: actionChildren, ...actionProps } = root.toast.actionProps ?? {}
  const text: ReactNode = actionChildren ?? children
  if (text === undefined || text === null) return null
  return renderPart(
    'button',
    { type: root.toast.type },
    { type: 'button' },
    { ...props, ...actionProps, children: text },
    'toast.action',
  )
}

export function Close(props: PartProps<ToastPartState>) {
  const root = useRoot('Close')
  return renderPart(
    'button',
    { type: root.toast.type },
    { type: 'button', onClick: () => root.store.close(root.toast.id) },
    props,
    'toast.close',
  )
}
