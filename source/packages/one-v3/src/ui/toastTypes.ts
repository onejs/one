import type { ElementProps, PartProps } from './parts'
import type { ReactNode } from 'react'

// Base UI's defaults: a toast closes itself after 5 seconds and the newest 3 show
export const TOAST_TIMEOUT = 5000
export const TOAST_LIMIT = 3

export type ToastCloseReason = 'dismiss' | 'timeout'

export type ToastSwipeDirection = 'up' | 'down' | 'left' | 'right'

export type ToastObject<Data extends object = object> = {
  id: string
  title?: ReactNode
  description?: ReactNode
  // the app styles by it; a `loading` toast never closes on its own
  type?: string
  // 0 keeps it until it is closed
  timeout?: number
  // a `high` toast is announced at once, a `low` one politely
  priority?: 'low' | 'high'
  transitionStatus?: 'starting' | 'ending'
  // counts updates, so a changed toast can be announced again
  updateKey?: number
  // past the provider's limit, kept for the app to hide or animate out
  limited?: boolean
  height?: number
  onClose?: (reason: ToastCloseReason) => void
  // after it leaves, once its exit has finished
  onRemove?: () => void
  // the action button's props; on ios its children and onClick
  actionProps?: Omit<ElementProps, 'onClick' | 'ref'> & { onClick?: () => void }
  data?: Data
}

export type ToastAddOptions<Data extends object = object> = Omit<
  ToastObject<Data>,
  'id' | 'transitionStatus' | 'updateKey' | 'limited' | 'height'
> & { id?: string }

export type ToastUpdateOptions<Data extends object = object> = Partial<
  Omit<ToastObject<Data>, 'id' | 'transitionStatus' | 'updateKey' | 'limited' | 'height'>
>

type PromiseStage<Value, Data extends object> =
  | string
  | ToastUpdateOptions<Data>
  | ((value: Value) => string | ToastUpdateOptions<Data>)

export type ToastPromiseOptions<Value, Data extends object = object> = {
  loading: string | ToastUpdateOptions<Data>
  success: PromiseStage<Value, Data>
  error: PromiseStage<unknown, Data>
}

export type ToastManagerEvent =
  | { action: 'add'; options: ToastAddOptions & { id: string } }
  | { action: 'close'; id: string | undefined }
  | { action: 'update'; id: string; updates: ToastUpdateOptions }
  // runs on the provider's store, which keeps the promise's value type
  | { action: 'promise'; run: (promiser: ToastPromiser) => void }

type ToastPromiser = {
  promise: <Value>(
    promise: Promise<Value>,
    options: ToastPromiseOptions<Value>,
  ) => Promise<Value>
}

export type ToastPosition =
  | 'top-left'
  | 'top-center'
  | 'top-right'
  | 'bottom-left'
  | 'bottom-center'
  | 'bottom-right'

export type ToastProviderProps = {
  children?: ReactNode
  // a manager made by createToastManager, to add toasts from outside React
  toastManager?: ToastManager
  timeout?: number
  limit?: number
  // bottom-right on web, top-center on ios
  position?: ToastPosition
  // List's default card shows a Close button: on web, not on ios
  closeButton?: boolean
}

export type ToastViewportProps = PartProps<ToastViewportState> & {
  // the gap past the safe area, 16 on every side unless given
  offset?: number | { top?: number; right?: number; bottom?: number; left?: number }
  // drops the fixed placement, for a layout the app owns
  unstyled?: boolean
}

export type ToastListProps = {
  // replaces the default card's content inside its Root
  renderItem?: (item: {
    toast: ToastObject
    index: number
    handleClose: () => void
  }) => ReactNode
}

export type UseToastManager<Data extends object = object> = {
  toasts: ToastObject<Data>[]
  add: (options: ToastAddOptions<Data>) => string
  close: (id?: string) => void
  update: (
    id: string,
    updates:
      | ToastUpdateOptions<Data>
      | ((previous: ToastObject<Data>) => ToastUpdateOptions<Data>),
  ) => void
  promise: <Value>(
    promise: Promise<Value>,
    options: ToastPromiseOptions<Value, Data>,
  ) => Promise<Value>
}

export type ToastManager = {
  subscribe: (listener: (event: ToastManagerEvent) => void) => () => void
  add: (options: ToastAddOptions) => string
  close: (id?: string) => void
  update: (id: string, updates: ToastUpdateOptions) => void
  promise: <Value>(
    promise: Promise<Value>,
    options: ToastPromiseOptions<Value>,
  ) => Promise<Value>
}

// the parts' state on every platform
export type ToastViewportState = { expanded: boolean }
export type ToastRootState = {
  expanded: boolean
  limited: boolean
  type: string | undefined
  swiping: boolean
  swipeDirection: ToastSwipeDirection | undefined
}
export type ToastContentState = { expanded: boolean; behind: boolean }
export type ToastPartState = { type: string | undefined }
