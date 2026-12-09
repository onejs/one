import {
  createContext,
  useCallback,
  useContext,
  useId,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ComponentType,
  type ReactNode,
} from 'react'
import { useWindowHeight } from '../platform/windowSize.native'
import { renderPart, type PartProps } from './parts'
import { changeDetails, type ChangeDetails } from './primitives/changeDetails'
import type { CSSProperties } from '../jsx'
import type { SheetInset } from './primitives/sheetInset'

export type DialogOpenChangeReason =
  | 'trigger-press'
  | 'escape-key'
  | 'swipe'
  | 'close-press'
  | 'outside-press'
export type DialogChangeDetails = ChangeDetails<DialogOpenChangeReason>
export type DialogPresentation = 'card' | 'sheet' | 'cover' | 'adaptive'
type ResolvedPresentation = Exclude<DialogPresentation, 'adaptive'>
export type DialogState = { open: boolean; presentation: ResolvedPresentation }

export type SheetScrollerProps = {
  children: ReactNode
  style: CSSProperties
  setScrollToTop: (reset: (() => void) | null) => void
}

function DOMSheetScroller({ children, style, setScrollToTop }: SheetScrollerProps) {
  const attach = useCallback(
    (node: HTMLElement | null) => {
      setScrollToTop(
        node &&
          (() => {
            node.scrollTop = 0
          }),
      )
    },
    [setScrollToTop],
  )
  return (
    <div ref={attach} style={style}>
      {children}
    </div>
  )
}

type DialogContextValue = DialogState & {
  modal: boolean
  revision: number
  snapPoints: readonly number[] | undefined
  defaultSnapPoint: number | undefined
  contentHeight: number
  fit: boolean
  onIsPresentedChange: (presented: boolean, reason?: DialogOpenChangeReason) => void
  onShow: () => void
  onDismiss: () => void
  titleId: string | undefined
  descriptionId: string | undefined
  setTitleId: (id: string | undefined) => void
  setDescriptionId: (id: string | undefined) => void
  setContentHeight: (height: number) => void
  scrollPopupIntoView: () => void
  setScrollToTop: SheetScrollerProps['setScrollToTop']
  SheetScroller: ComponentType<SheetScrollerProps>
  requestClose: (reason: DialogOpenChangeReason) => DialogChangeDetails
  requestOpen: () => void
}

const DialogContext = createContext<DialogContextValue | null>(null)

export function useDialogContext(part: string) {
  const context = useContext(DialogContext)
  if (!context) throw new Error(`Dialog.${part} must be inside Dialog.Root`)
  return context
}

export function useDialogPresentation(): ResolvedPresentation {
  return useContext(DialogContext)?.presentation ?? 'card'
}

function scrollNothing() {}

// returns the popup's scroller to its top, so a pane swapped in place inside
// the sheet opens at its header
export function useDialogScrollIntoView() {
  return useContext(DialogContext)?.scrollPopupIntoView ?? scrollNothing
}

const OPEN_STATES: Record<ResolvedPresentation, DialogState> = {
  card: { open: true, presentation: 'card' },
  sheet: { open: true, presentation: 'sheet' },
  cover: { open: true, presentation: 'cover' },
}
const CLOSED_STATES: Record<ResolvedPresentation, DialogState> = {
  card: { open: false, presentation: 'card' },
  sheet: { open: false, presentation: 'sheet' },
  cover: { open: false, presentation: 'cover' },
}
const OPEN_ATTRIBUTES: Record<ResolvedPresentation, Record<`data-${string}`, string>> = {
  card: { 'data-open': '', 'data-presentation': 'card' },
  sheet: { 'data-open': '', 'data-presentation': 'sheet' },
  cover: { 'data-open': '', 'data-presentation': 'cover' },
}
const CLOSED_ATTRIBUTES: Record<
  ResolvedPresentation,
  Record<`data-${string}`, string>
> = {
  card: { 'data-closed': '', 'data-presentation': 'card' },
  sheet: { 'data-closed': '', 'data-presentation': 'sheet' },
  cover: { 'data-closed': '', 'data-presentation': 'cover' },
}

function state(context: DialogContextValue): DialogState {
  return context.open
    ? OPEN_STATES[context.presentation]
    : CLOSED_STATES[context.presentation]
}

function attributes(context: DialogContextValue) {
  return context.open
    ? OPEN_ATTRIBUTES[context.presentation]
    : CLOSED_ATTRIBUTES[context.presentation]
}

export type DialogRootProps = {
  open: boolean
  onOpenChange?: (open: boolean, details: DialogChangeDetails) => void
  onOpenChangeComplete?: (open: boolean) => void
  presentation?: DialogPresentation
  // false leaves the screen behind the sheet live
  modal?: boolean
  // fractions of the screen up to 1, or heights in points above 1. without
  // snap points a sheet fits its content.
  snapPoints?: readonly number[]
  defaultSnapPoint?: number
  // the web's; UIKit and Android place and focus the sheet themselves
  inset?: SheetInset
  initialFocus?: 'first' | 'popup'
  children: ReactNode
}

export function NativeRoot({
  open,
  onOpenChange,
  onOpenChangeComplete,
  presentation,
  modal = true,
  snapPoints,
  defaultSnapPoint,
  fitCard = false,
  sheetScroller: SheetScroller = DOMSheetScroller,
  children,
}: Omit<DialogRootProps, 'presentation'> & {
  presentation: ResolvedPresentation
  fitCard?: boolean
  sheetScroller?: ComponentType<SheetScrollerProps>
}) {
  const [titleId, setTitleId] = useState<string>()
  const [descriptionId, setDescriptionId] = useState<string>()
  const [contentHeight, setContentHeight] = useState(0)
  // clear any prior measurement while closed so the next presentation starts
  // fitted instead of clamping UIKit to a stale or unpresented box height.
  useLayoutEffect(() => {
    if (!open) setContentHeight(0)
  }, [open])
  // a refused swipe re-presents: a new revision makes the native side take
  // isPresented from React again instead of from its own dismissal.
  const [revision, setRevision] = useState(0)
  const scrollToTop = useRef<(() => void) | null>(null)
  const latest = useRef({ open, onOpenChange, onOpenChangeComplete })
  useLayoutEffect(() => {
    latest.current = { open, onOpenChange, onOpenChangeComplete }
  })

  const requestClose = useCallback((reason: DialogOpenChangeReason) => {
    const details = changeDetails(reason)
    latest.current.onOpenChange?.(false, details)
    return details
  }, [])
  const requestOpen = useCallback(() => {
    latest.current.onOpenChange?.(true, changeDetails('trigger-press'))
  }, [])
  const setScrollToTop = useCallback<SheetScrollerProps['setScrollToTop']>((reset) => {
    scrollToTop.current = reset
  }, [])
  const scrollPopupIntoView = useCallback(() => {
    scrollToTop.current?.()
  }, [])
  const onIsPresentedChange = useCallback(
    (presented: boolean, reason: DialogOpenChangeReason = 'swipe') => {
      if (presented || !latest.current.open) return
      requestClose(reason)
      setRevision((current) => current + 1)
    },
    [requestClose],
  )
  const onShow = useCallback(() => latest.current.onOpenChangeComplete?.(true), [])
  const onDismiss = useCallback(() => latest.current.onOpenChangeComplete?.(false), [])

  const fit =
    presentation === 'sheet' ? !snapPoints?.length : fitCard && presentation === 'card'
  const value = useMemo<DialogContextValue>(
    () => ({
      open,
      presentation,
      modal,
      revision,
      snapPoints,
      defaultSnapPoint,
      contentHeight: open ? contentHeight : 0,
      fit,
      onIsPresentedChange,
      onShow,
      onDismiss,
      titleId,
      descriptionId,
      setTitleId,
      setDescriptionId,
      setContentHeight,
      scrollPopupIntoView,
      setScrollToTop,
      SheetScroller,
      requestClose,
      requestOpen,
    }),
    [
      open,
      presentation,
      modal,
      revision,
      snapPoints,
      defaultSnapPoint,
      contentHeight,
      fit,
      onIsPresentedChange,
      onShow,
      onDismiss,
      titleId,
      descriptionId,
      scrollPopupIntoView,
      setScrollToTop,
      SheetScroller,
      requestClose,
      requestOpen,
    ],
  )

  return <DialogContext.Provider value={value}>{children}</DialogContext.Provider>
}

export function Trigger(props: PartProps<DialogState>) {
  const context = useDialogContext('Trigger')
  return renderPart(
    'button',
    state(context),
    {
      type: 'button',
      'aria-haspopup': 'dialog',
      'aria-expanded': context.open,
      onClick: context.requestOpen,
      ...attributes(context),
    },
    props,
    'dialog.trigger',
  )
}

// the system draws the dimming; this keeps the anatomy shared.
export function Backdrop(_: PartProps<DialogState> & { forceRender?: boolean }) {
  return null
}

// the share of the screen a fitted sheet grows to before its content scrolls
const SHEET_MAX = 0.85

// a ref that reports an element's border box height while `measuring`.
// ignore zero-width measurements from an unpresented native sheet container
// (NativeSheet starts with frame.width = 0 until UIKit sends its first layout).
function useHeight(measuring: boolean, report: (height: number) => void) {
  return useCallback(
    (node: HTMLElement | null) => {
      if (!node || !measuring) return
      const observer = new ResizeObserver(([entry]) => {
        const box = entry?.borderBoxSize[0]
        if (box && box.inlineSize > 0 && box.blockSize > 0)
          report(Math.ceil(box.blockSize))
      })
      observer.observe(node)
      return () => observer.disconnect()
    },
    [measuring, report],
  )
}

const FIT_STYLE = { flexShrink: 0, maxWidth: '100%' } as const
const FILL_STYLE = { flex: 1 } as const

export function Popup({
  children,
  scrollbarWidth,
  ...props
}: PartProps<DialogState> & {
  scrollbarWidth?: CSSProperties['scrollbarWidth']
}) {
  const context = useDialogContext('Popup')
  const { fit, contentHeight, setContentHeight, setScrollToTop, SheetScroller } = context
  const sheet = context.presentation === 'sheet'
  const windowHeight = useWindowHeight(sheet && fit && context.open)
  // a fitted sheet grows with its panel up to SHEET_MAX of the screen, then
  // its panel scrolls
  const maxHeight = sheet ? Math.round(windowHeight * SHEET_MAX) : Infinity
  const report = useCallback(
    (height: number) => setContentHeight(Math.min(height, maxHeight)),
    [maxHeight, setContentHeight],
  )
  // a fitted dialog measures its panel; every other presentation fills the
  // frame the system gives it
  const measure = useHeight(fit && context.open, report)
  const popup = renderPart(
    'div',
    state(context),
    {
      ref: measure,
      role: 'dialog',
      'aria-modal': context.modal,
      'aria-labelledby': context.titleId,
      'aria-describedby': context.descriptionId,
      style: fit || sheet ? FIT_STYLE : FILL_STYLE,
      ...attributes(context),
    },
    { ...props, children },
    'dialog.popup',
  )
  if (!sheet) return popup
  // a sheet's one scroller, so the system hands each drag between scrolling
  // and resizing. the panel lays out inside it, so its own padding and gaps
  // reach its parts and a fitted measure counts all of them. a card and a
  // cover leave scrolling to their content.
  return (
    <SheetScroller
      setScrollToTop={setScrollToTop}
      style={
        fit
          ? {
              overflowY: 'auto',
              scrollbarWidth,
              flexShrink: 0,
              height: contentHeight || undefined,
            }
          : { overflowY: 'auto', scrollbarWidth, flex: 1 }
      }
    >
      {popup}
    </SheetScroller>
  )
}

function useLabelId(register: (id: string | undefined) => void) {
  const id = useId()
  useLayoutEffect(() => {
    register(id)
    return () => register(undefined)
  }, [id, register])
  return id
}

export function Title(props: PartProps<DialogState>) {
  const context = useDialogContext('Title')
  const id = useLabelId(context.setTitleId)
  return renderPart('h2', state(context), { id }, props, 'dialog.title')
}

export function Description(props: PartProps<DialogState>) {
  const context = useDialogContext('Description')
  const id = useLabelId(context.setDescriptionId)
  return renderPart('p', state(context), { id }, props, 'dialog.description')
}

export function Close(props: PartProps<DialogState>) {
  const context = useDialogContext('Close')
  return renderPart(
    'button',
    state(context),
    { type: 'button', onClick: () => context.requestClose('close-press') },
    props,
    'dialog.close',
  )
}
