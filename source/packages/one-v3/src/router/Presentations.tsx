import { createContext, useContext, useEffect, useMemo, useState } from 'react'
import type { ScreenEntry } from './Stack'
import type { UIKitStackOptions } from './uikitStackTypes'
import type { ComponentType, ReactNode } from 'react'

export type ModalPresentationOptions = Pick<UIKitStackOptions, 'gestureEnabled' | 'title'>
export type SheetPresentationOptions = ModalPresentationOptions &
  Pick<
    UIKitStackOptions,
    | 'sheetAllowedDetents'
    | 'sheetGrabberVisible'
    | 'sheetCornerRadius'
    | 'sheetExpandsWhenScrolledToEdge'
  >

type PresentationProps<Options> = {
  open: boolean
  onOpenChange(open: boolean): void
  options: Options
  screen: ScreenEntry
  children: ReactNode
}

export type ModalPresentationProps = PresentationProps<ModalPresentationOptions>
export type SheetPresentationProps = PresentationProps<SheetPresentationOptions>
export type WebPresentations = {
  sheet?: ComponentType<SheetPresentationProps>
  modal?: ComponentType<ModalPresentationProps>
}

export type PresentationsProps = { web?: WebPresentations; children?: ReactNode }

const WebPresentationsContext = /* @__PURE__ */ createContext<
  WebPresentations | undefined
>(undefined)

export function Presentations({ web, children }: PresentationsProps) {
  const { sheet, modal } = web ?? {}
  const value = useMemo(
    () => (sheet || modal ? { sheet, modal } : undefined),
    [sheet, modal],
  )
  return <WebPresentationsContext value={value}>{children}</WebPresentationsContext>
}

export function presentationType(presentation?: string) {
  if (!presentation || presentation === 'card' || presentation === 'push') return
  if (
    presentation === 'sheet' ||
    presentation === 'formSheet' ||
    presentation === 'pageSheet'
  )
    return 'sheet'
  return 'modal'
}

export function PresentationScreen({
  screen,
  dismiss,
}: {
  screen: ScreenEntry
  dismiss: () => void
}) {
  const presentations = useContext(WebPresentationsContext)
  const type = presentationType(screen.options.presentation)
  const Renderer = type && presentations?.[type]
  const [open, setOpen] = useState(false)
  useEffect(() => setOpen(true), [])
  if (!Renderer) return screen.element
  return (
    <Renderer
      open={open}
      onOpenChange={(next) => {
        if (!next) dismiss()
      }}
      options={screen.options}
      screen={screen}
    >
      {screen.element}
    </Renderer>
  )
}
