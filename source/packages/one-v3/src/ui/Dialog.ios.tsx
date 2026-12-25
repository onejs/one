import {
  useCallback,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ReactNode,
} from 'react'
import {
  FullScreenCover as IOSFullScreenCover,
  Sheet as IOSSheet,
} from '../platform/Sheet.plain.ios'
import { useSafeAreaInsets } from '../router/safeArea'
import { NativeRoot, useDialogContext, type DialogRootProps } from './dialogNative'
import { useCompactWidth } from './primitives/compactWidth'
import type { SheetProps } from '../platform/generated/sheetTypes'

export {
  Backdrop,
  Close,
  Description,
  Popup,
  Title,
  Trigger,
  useDialogPresentation,
  useDialogScrollIntoView,
} from './dialogNative'
export type {
  DialogChangeDetails,
  DialogOpenChangeReason,
  DialogPresentation,
  DialogRootProps,
  DialogState,
} from './dialogNative'
export type { SheetInset, SheetInsetSide, SheetInsetValue } from './primitives/sheetInset'

type Detent = { fraction: number } | { height: number }
type SheetSizing =
  | { presentationSizing: 'form' | 'fitted' }
  | { presentationDetents: Detent[] }

// adaptive resolves as on the web: a sheet sized to its content on a compact
// width, a card on a regular one. a card is a form sheet fitted to its content.
export function Root({ presentation = 'card', ...props }: DialogRootProps) {
  const adaptive = presentation === 'adaptive'
  const compact = useCompactWidth(adaptive)
  return (
    <NativeRoot
      {...props}
      presentation={adaptive ? (compact ? 'sheet' : 'card') : presentation}
      fitCard
    />
  )
}

export function Viewport({
  background,
  nativeSheet,
  keepMounted = false,
  children,
}: {
  background?: string
  nativeSheet?: Pick<
    SheetProps,
    'presentationDragIndicator' | 'presentationContentInteraction'
  >
  keepMounted?: boolean
  children: ReactNode
}) {
  const {
    open,
    presentation,
    modal,
    revision,
    snapPoints,
    contentHeight,
    onIsPresentedChange,
    onDismiss,
  } = useDialogContext('Viewport')
  // defer mounting the native sheet and dialog subtree until opened, and keep
  // it mounted through dismissal until UIKit reports the close transition done.
  const [mounted, setMounted] = useState(open)
  if (open && !mounted) setMounted(true)
  const openRef = useRef(open)
  useLayoutEffect(() => {
    openRef.current = open
  }, [open])
  const handleDismiss = useCallback(() => {
    onDismiss()
    if (!keepMounted && !openRef.current) setMounted(false)
  }, [keepMounted, onDismiss])
  const bottomInset = useSafeAreaInsets().bottom
  const sizing = useMemo<SheetSizing>(() => {
    if (presentation === 'card') return { presentationSizing: 'fitted' }
    if (snapPoints?.length) {
      return {
        presentationDetents: snapPoints.map((point) =>
          point <= 1 ? { fraction: point } : { height: point },
        ),
      }
    }
    if (!contentHeight) return { presentationSizing: 'fitted' }
    // a height detent leaves out the bottom safe area, which the panel already
    // pads for under the home indicator. a panel shorter than that area has no such padding
    const height =
      contentHeight > bottomInset ? contentHeight - bottomInset : contentHeight
    return { presentationDetents: [{ height }] }
  }, [presentation, snapPoints, contentHeight, bottomInset])
  if (!open && !mounted && !keepMounted) return null
  if (presentation === 'cover') {
    return (
      <IOSFullScreenCover
        isPresented={open}
        revision={revision}
        onIsPresentedChange={onIsPresentedChange}
        onDismiss={handleDismiss}
      >
        {children}
      </IOSFullScreenCover>
    )
  }
  return (
    <IOSSheet
      isPresented={open}
      revision={revision}
      onIsPresentedChange={onIsPresentedChange}
      onDismiss={handleDismiss}
      presentationBackground={background}
      presentationBackgroundInteraction={modal ? 'automatic' : 'enabled'}
      {...nativeSheet}
      {...sizing}
    >
      {children}
    </IOSSheet>
  )
}
