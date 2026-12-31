import {
  presentationRecord,
  sheetRecord,
} from '@one/runtime/android/presentation-records'
import { NativeContainerHost } from '@one/runtime/ios/native-container'
import { NativeView } from '@one/runtime/native/view'
import { ScrollFlag, type ScrollProps } from '@one/runtime/web/coreContract'
import { ScrollView, type PeachInstance } from '@one/runtime/web/react-client'
import { useCallback, useLayoutEffect, useRef, useState, type ReactNode } from 'react'
import { useSizeClass } from '../platform/adaptive/plain.android'
import { useWindowSize } from '../platform/windowSize.native'
import {
  NativeRoot,
  useDialogContext,
  type DialogRootProps,
  type SheetScrollerProps,
} from './dialogNative'
import { Scope } from './Focus'
import type { SheetProps } from '../platform/generated/sheetTypes'
import type {} from '@one/runtime/native/hostCallContract'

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

const sheetScroll: ScrollProps = {
  flags: ScrollFlag.nested,
  alwaysBounce: 0,
  deceleration: 0,
  decelerationRate: 0,
  snapInterval: 0,
  snapAlignment: 0,
  snapOffsets: [],
  refreshBaseTopInset: 0,
  refreshProgressViewOffset: 0,
}

function AndroidSheetScroller({ children, style, setScrollToTop }: SheetScrollerProps) {
  const attach = useCallback(
    (node: PeachInstance | null) => {
      setScrollToTop(node && (() => __peachCall('scrollTo', node.node, 0, 0, 0)))
    },
    [setScrollToTop],
  )
  return (
    <ScrollView
      ref={attach}
      cssStyle={{ display: 'flex', flexDirection: 'column', ...style }}
      scroll={sheetScroll}
    >
      {children}
    </ScrollView>
  )
}

export function Root({ presentation = 'card', ...props }: DialogRootProps) {
  const { horizontal } = useSizeClass()
  const resolved =
    presentation === 'adaptive'
      ? horizontal === 'compact'
        ? 'sheet'
        : 'card'
      : presentation
  return (
    <NativeRoot
      {...props}
      presentation={resolved}
      fitCard
      sheetScroller={AndroidSheetScroller}
    />
  )
}

function OpenAndroidViewport({
  nativeSheet,
  children,
}: {
  nativeSheet?: Pick<
    SheetProps,
    'presentationDragIndicator' | 'presentationContentInteraction'
  >
  children: ReactNode
}) {
  const dialog = useDialogContext('Viewport')
  const { width, height } = useWindowSize()
  const controller = useRef<{ send(spec: object): void }>(null)
  const [frame, setFrame] = useState<{ width: number; height: number }>()
  const sheet = dialog.presentation === 'sheet'
  const cover = dialog.presentation === 'cover'
  useLayoutEffect(() => {
    controller.current?.send(
      sheet
        ? sheetRecord({
            open: true,
            revision: dialog.revision,
            modal: dialog.modal,
            detents: dialog.snapPoints ?? [],
            initialDetent: dialog.defaultSnapPoint,
            contentHeight: dialog.contentHeight,
            dragIndicator: nativeSheet?.presentationDragIndicator === 'visible',
          })
        : presentationRecord({
            kind: cover ? 'dialog' : 'materialCard',
            open: true,
            revision: dialog.revision,
            dismissOutside: true,
          }),
    )
  })
  return (
    <NativeContainerHost
      key={sheet ? 'sheet' : dialog.presentation}
      kind={sheet ? 'androidSheet' : 'androidDOMPresentation'}
      controller={controller}
      pointerEvents="box-none"
      // its window is over the page, so no scroller around it counts or scrolls to it
      style={{ position: 'fixed', width: 0, height: 0 }}
      onEvent={({ event, payload }) => {
        if (event === 'dismiss') {
          dialog.onIsPresentedChange(false, sheet ? 'swipe' : 'outside-press')
        } else if (event === 'shown') {
          dialog.onShow()
        } else if (event === 'layout') {
          const { width, height } = payload
          if (typeof width === 'number' && typeof height === 'number')
            setFrame({ width, height })
        }
      }}
    >
      {(!sheet || frame) && (
        <NativeView
          style={{
            width: frame?.width ?? (cover ? width : Math.min(560, width - 48)),
            height: sheet
              ? frame?.height
              : cover
                ? height
                : dialog.contentHeight || undefined,
            flexDirection: 'column',
          }}
        >
          <Scope
            autoFocus
            contain={dialog.modal}
            restore
            style={{ display: 'flex', flexDirection: 'column', flex: 1, minHeight: 0 }}
            onKeyDown={(event) => {
              if (
                event.key !== 'Escape' ||
                event.defaultPrevented ||
                event.nativeEvent.isComposing
              )
                return
              event.preventDefault()
              dialog.requestClose('escape-key')
            }}
          >
            {children}
          </Scope>
        </NativeView>
      )}
    </NativeContainerHost>
  )
}

export function Viewport({
  nativeSheet,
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
  const dialog = useDialogContext('Viewport')
  const wasOpen = useRef(dialog.open)
  useLayoutEffect(() => {
    if (wasOpen.current && !dialog.open) dialog.onDismiss()
    wasOpen.current = dialog.open
  })
  if (!dialog.open) return null
  return <OpenAndroidViewport nativeSheet={nativeSheet}>{children}</OpenAndroidViewport>
}
