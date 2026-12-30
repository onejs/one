import '../ui.css'
import {
  useCallback,
  useId,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type Ref,
  type RefObject,
  type SyntheticEvent,
} from 'react'
import { changeDetails, type ChangeDetails } from './changeDetails'
import { useCompactWidth } from './compactWidth'
import { flushPopupChanges } from './flushPopupChanges'
import { focusLeftBehind } from './focus'
import { laidOutRect, transformOrigin } from './glide'
import { animationsFinished } from './transitions'
import type { CSSProperties } from '../../jsx'

// web: the popover="auto" element Menu, ContextMenu, Popover and Select share. the
// browser owns light dismiss, Escape, top-layer stacking and focus return;
// this owns open state, the cancelable change and placement; enter and exit
// motion is the app's css on :popover-open. a
// Tooltip's element is popover="manual", which only the tooltip opens and closes.

declare global {
  interface HTMLElement {
    showPopover(options?: { source?: HTMLElement }): void
  }
}

export type PopupSide = 'top' | 'bottom' | 'inline-start' | 'inline-end'
// an anchored popup, a bottom sheet (Dialog's sheet parts), or a sheet below
// 600px wide and a popup above, as an adaptive Dialog resolves
export type PopupPresentation = 'popup' | 'sheet' | 'adaptive'

// whether a popup presents as a sheet
export function useSheetPresentation(presentation: PopupPresentation = 'popup') {
  const compact = useCompactWidth(presentation === 'adaptive')
  return presentation === 'sheet' || (presentation === 'adaptive' && compact)
}
export type PopupAlign = 'start' | 'center' | 'end'

export type PopoverEngine<Reason extends string> = {
  open: boolean
  // presented in a sheet, with no popover element: show and close change the
  // state the sheet follows, and a trigger opens it itself
  sheet: boolean
  // a close the sheet asks for, false when the change was canceled
  closeSheet: (reason: Reason, event: Event | undefined) => boolean
  // the sheet finished entering or leaving
  sheetSettled: (open: boolean) => void
  side: PopupSide | undefined
  align: PopupAlign | undefined
  triggerId: string
  setTriggerId: (id: string | undefined) => void
  popupId: string
  setPopupId: (id: string | undefined) => void
  anchorName: string
  // what the popup is placed against: the trigger, or a context menu's point
  triggerRef: RefObject<HTMLElement | null>
  popupRef: Ref<HTMLElement>
  // reads the side and alignment again after the popup moves to another anchor
  place: () => void
  // where focus goes on close when it is not the trigger
  setReturnFocus: (element: HTMLElement | null) => void
  setPending: (reason: Reason, event: SyntheticEvent | Event | undefined) => void
  show: (reason: Reason, event: SyntheticEvent | undefined) => void
  close: (reason: Reason, event: SyntheticEvent | undefined) => void
  // keeps a popup opened by a press open when that press lifts
  holdThroughLift: () => void
}

type Pending<Reason> = { reason: Reason; event: Event | undefined }

let activeShowDepth = 0

function withActiveShow(active: boolean, run: () => void) {
  if (!active) {
    run()
    return
  }
  activeShowDepth += 1
  try {
    run()
  } finally {
    activeShowDepth -= 1
  }
}

function hideSynchronized(flag: RefObject<boolean>, element: HTMLElement) {
  flag.current = true
  try {
    element.hidePopover()
  } finally {
    flag.current = false
  }
}

// the browser's light dismiss hears presses in this document only. frames outside
// an open popup take no presses, so one there lands beside the popup and closes it
let framesYield = false
function yieldFrames() {
  if (framesYield || process.env.VITE_NATIVE === '1') return
  // one test's headless document has neither stylesheets of its own nor frames
  if (typeof CSSStyleSheet === 'undefined') return
  framesYield = true
  const sheet = new CSSStyleSheet()
  sheet.replaceSync(
    ':root:has([popover=auto]:popover-open) iframe:not([popover=auto]:popover-open iframe) { pointer-events: none }',
  )
  document.adoptedStyleSheets.push(sheet)
}

// chromium throws InvalidStateError if showPopover() runs while another popover
// is still mid-show (e.g. a tooltip opening on focus during a menu transition).
// defer to the next animation frame because V8 drains microtasks before C++
// ShowPopoverInternal exits and clears its document-wide showing guard.
export function showPopoverSafely(
  element: HTMLElement,
  source: HTMLElement | undefined,
  canStillShow: () => boolean,
  onAttempt?: () => () => void,
  retried = false,
) {
  if (!canStillShow() || !element.isConnected || element.matches(':popover-open')) return
  if (activeShowDepth > 0) {
    requestAnimationFrame(() =>
      showPopoverSafely(element, source, canStillShow, onAttempt, true),
    )
    return
  }
  const finish = onAttempt?.()
  activeShowDepth += 1
  try {
    element.showPopover({ source })
  } catch (error) {
    if (
      !retried &&
      error instanceof DOMException &&
      error.name === 'InvalidStateError' &&
      element.isConnected &&
      !element.matches(':popover-open')
    ) {
      requestAnimationFrame(() =>
        showPopoverSafely(element, source, canStillShow, onAttempt, true),
      )
      return
    }
    throw error
  } finally {
    activeShowDepth -= 1
    finish?.()
  }
}

export function usePopoverEngine<Reason extends string>({
  open: controlledOpen,
  openReason,
  dismissReason,
  onOpenChange,
  onOpenChangeComplete,
  focusOnOpen,
  returnFocus: returnsFocus = true,
  sheet = false,
}: {
  open?: boolean
  sheet?: boolean
  // the reasons for a toggle the browser started: a popovertarget press, a light dismiss
  openReason: Reason
  dismissReason: Reason
  onOpenChange?: (open: boolean, details: ChangeDetails<Reason>) => void
  onOpenChangeComplete?: (open: boolean) => void
  focusOnOpen: (popup: HTMLElement) => void
  // false for a popup that never takes focus, such as a tooltip
  returnFocus?: boolean
}): PopoverEngine<Reason> {
  const id = useId()
  const [triggerOverride, setTriggerId] = useState<string>()
  const [popupOverride, setPopupId] = useState<string>()
  const triggerId = triggerOverride ?? `${id}trigger`
  const popupId = popupOverride ?? `${id}popup`
  const anchorName = `--one-ui-popup${id.replace(/[^a-zA-Z0-9_-]/g, '')}`
  const [internalOpen, setOpen] = useState(false)
  const open = controlledOpen ?? internalOpen
  const [placement, setPlacement] = useState<{ side: PopupSide; align: PopupAlign }>()
  const trigger = useRef<HTMLElement | null>(null)
  const popup = useRef<HTMLElement | null>(null)
  const pending = useRef<Pending<Reason> | undefined>(undefined)
  const returnFocus = useRef<HTMLElement | null>(null)
  const liftGuard = useRef<(() => void) | null>(null)
  const reopening = useRef(false)
  const undoing = useRef(false)
  const generation = useRef(0)
  const showToken = useRef(0)
  const controlled = useRef(controlledOpen)
  const synchronizing = useRef(false)
  const callbacks = useRef({ onOpenChange, onOpenChangeComplete, focusOnOpen })
  const sheetRef = useRef({ sheet, open })
  useLayoutEffect(() => {
    callbacks.current = { onOpenChange, onOpenChangeComplete, focusOnOpen }
    controlled.current = controlledOpen
    reasons.current.returnsFocus = returnsFocus
    sheetRef.current = { sheet, open }
  })
  const reasons = useRef({ openReason, dismissReason, returnsFocus })

  const setReturnFocus = useCallback((element: HTMLElement | null) => {
    returnFocus.current = element
  }, [])
  const setPending = useCallback(
    (reason: Reason, event: SyntheticEvent | Event | undefined) => {
      pending.current = {
        reason,
        event: event instanceof Event ? event : event?.nativeEvent,
      }
    },
    [],
  )
  const changeSheet = useCallback(
    (
      opening: boolean,
      reason: Reason,
      event: SyntheticEvent | Event | undefined,
    ): boolean => {
      if (sheetRef.current.open === opening) return true
      const details = changeDetails<Reason>(
        reason,
        event instanceof Event ? event : event?.nativeEvent,
      )
      callbacks.current.onOpenChange?.(opening, details)
      if (details.canceled) return false
      generation.current += 1
      sheetRef.current.open = opening
      if (controlled.current === undefined) setOpen(opening)
      return true
    },
    [],
  )
  const closeSheet = useCallback(
    (reason: Reason, event: Event | undefined) => changeSheet(false, reason, event),
    [changeSheet],
  )
  const sheetSettled = useCallback((opening: boolean) => {
    callbacks.current.onOpenChangeComplete?.(opening)
  }, [])
  // the sheet's content takes focus once it is shown
  useLayoutEffect(() => {
    if (!sheet || !open) return
    const frame = requestAnimationFrame(() => {
      if (popup.current) callbacks.current.focusOnOpen(popup.current)
    })
    return () => cancelAnimationFrame(frame)
  }, [sheet, open])
  const show = useCallback(
    (reason: Reason, event: SyntheticEvent | undefined) => {
      if (sheetRef.current.sheet) {
        changeSheet(true, reason, event)
        return
      }
      const element = popup.current
      if (!element || element.matches(':popover-open')) return
      reopening.current = false
      undoing.current = false
      const token = ++showToken.current
      setPending(reason, event)
      showPopoverSafely(
        element,
        trigger.current ?? undefined,
        () => popup.current === element && showToken.current === token,
      )
    },
    [setPending, changeSheet],
  )
  const close = useCallback(
    (reason: Reason, event: SyntheticEvent | undefined) => {
      if (sheetRef.current.sheet) {
        changeSheet(false, reason, event)
        return
      }
      reopening.current = false
      undoing.current = false
      showToken.current += 1
      if (!popup.current?.matches(':popover-open')) return
      setPending(reason, event)
      popup.current.hidePopover()
    },
    [setPending, changeSheet],
  )

  useLayoutEffect(() => {
    const element = popup.current
    if (!element || controlledOpen === undefined || sheet) return
    reopening.current = false
    undoing.current = false
    const token = ++showToken.current
    const frame = requestAnimationFrame(() => {
      if (!element.isConnected || element.matches(':popover-open') === controlledOpen)
        return
      if (controlledOpen) {
        showPopoverSafely(
          element,
          trigger.current ?? undefined,
          () => popup.current === element && showToken.current === token,
          () => {
            synchronizing.current = true
            return () => {
              synchronizing.current = false
            }
          },
        )
      } else {
        hideSynchronized(synchronizing, element)
      }
    })
    return () => {
      reopening.current = false
      undoing.current = false
      showToken.current += 1
      cancelAnimationFrame(frame)
    }
  }, [controlledOpen, sheet])
  // a popover opened by a press is light dismissed when that press lifts (WebKit,
  // and Chromium's mouse events after a touch), so until the next press or key a
  // close with no cause is undone
  const holdThroughLift = useCallback(() => {
    if (liftGuard.current) return
    const end = () => {
      liftGuard.current = null
      window.removeEventListener('pointerdown', end, true)
      window.removeEventListener('keydown', end, true)
    }
    liftGuard.current = end
    window.addEventListener('pointerdown', end, true)
    window.addEventListener('keydown', end, true)
  }, [])
  useLayoutEffect(() => () => liftGuard.current?.(), [])

  // which fallback the browser chose is not reported, so it is read from both
  // rects as laid out, anchor positioning included, before the first frame
  // paints: after a show script ran, and otherwise (a show the browser started
  // from a popovertarget press) in the frame that first draws the popup
  const place = useCallback(() => {
    const element = popup.current
    if (!element || !trigger.current) return
    const current = generation.current
    const measure = () => {
      const anchor = trigger.current
      if (!anchor || !element.matches(':popover-open') || generation.current !== current)
        return
      const rect = laidOutRect(element)
      const anchorRect = anchor.getBoundingClientRect()
      const rtl = getComputedStyle(element).direction === 'rtl'
      const right = rect.left >= anchorRect.right - 1
      const left = rect.right <= anchorRect.left + 1
      const side: PopupSide =
        rect.bottom <= anchorRect.top + 1
          ? 'top'
          : rect.top >= anchorRect.bottom - 1
            ? 'bottom'
            : right || left
              ? right !== rtl
                ? 'inline-end'
                : 'inline-start'
              : 'bottom'
      const inline = side === 'inline-start' || side === 'inline-end'
      const [start, end, anchorStart, anchorEnd] = inline
        ? [rect.top, rect.bottom, anchorRect.top, anchorRect.bottom]
        : rtl
          ? [-rect.right, -rect.left, -anchorRect.right, -anchorRect.left]
          : [rect.left, rect.right, anchorRect.left, anchorRect.right]
      const align: PopupAlign =
        Math.abs(start - anchorStart) < 1
          ? 'start'
          : Math.abs(end - anchorEnd) < 1
            ? 'end'
            : 'center'
      transformOrigin(element, anchor)
      flushPopupChanges(() =>
        setPlacement((placed) =>
          placed?.side === side && placed.align === align ? placed : { side, align },
        ),
      )
    }
    queueMicrotask(() => {
      if (element.matches(':popover-open')) measure()
      else requestAnimationFrame(measure)
    })
  }, [])

  const popupRef = useCallback(
    (element: HTMLElement | null) => {
      popup.current = element
      if (!element) return
      yieldFrames()

      // the browser hands focus back to what held it before the popup opened, which
      // inside a dialog is a control there, so a popup that held focus returns it
      // to its trigger — unless the action that closed it moved focus somewhere new.
      // a press outside it inside a modal dialog focuses the dialog itself, which
      // counts as the page
      let heldFocus = false
      let focusBeforeOpen: Element | null = null
      const onBeforeToggle = (event: ToggleEvent) => {
        const opening = event.newState === 'open'
        withActiveShow(opening, () => {
          if (opening) focusBeforeOpen = document.activeElement
          else heldFocus = element.contains(document.activeElement)
          if (opening) {
            element.removeAttribute('data-one-exiting')
            unpin(element)
          }
          const cause = pending.current
          pending.current = undefined
          if (reopening.current) {
            reopening.current = false
            return
          }
          // undoes a close, since a closing toggle cannot be canceled. the hide is
          // still running, so the popup reopens in the next frame, before it paints
          const reopen = () => {
            const focused = document.activeElement
            reopening.current = true
            undoing.current = true
            const token = ++showToken.current
            requestAnimationFrame(() => {
              if (
                !element.isConnected ||
                popup.current !== element ||
                showToken.current !== token
              ) {
                if (showToken.current === token) {
                  reopening.current = false
                  undoing.current = false
                }
                return
              }
              showPopoverSafely(
                element,
                trigger.current ?? undefined,
                () => popup.current === element && showToken.current === token,
              )
              if (focused instanceof HTMLElement && element.contains(focused)) {
                focused.focus({ preventScroll: true })
              }
            })
          }
          if (!opening && !cause && liftGuard.current) {
            reopen()
            return
          }
          const details = changeDetails<Reason>(
            cause?.reason ??
              (opening ? reasons.current.openReason : reasons.current.dismissReason),
            cause?.event ?? event,
          )
          if (!synchronizing.current) {
            if (controlled.current === undefined)
              callbacks.current.onOpenChange?.(opening, details)
            else
              flushPopupChanges(() => callbacks.current.onOpenChange?.(opening, details))
          }
          if (
            details.canceled ||
            (controlled.current !== undefined && controlled.current !== opening)
          ) {
            if (opening) event.preventDefault()
            else reopen()
            return
          }
          generation.current += 1
          if (opening) place()
          else pin(element)
          if (controlled.current === undefined) flushPopupChanges(() => setOpen(opening))
          if (!opening && !element.hasAttribute('data-instant'))
            element.setAttribute('data-one-exiting', '')
        })
      }

      const onToggle = (event: ToggleEvent) => {
        if (undoing.current) {
          if (event.newState === 'open') undoing.current = false
          return
        }
        const current = generation.current
        const opening = event.newState === 'open'
        if (opening) {
          callbacks.current.focusOnOpen(element)
        } else if (
          reasons.current.returnsFocus &&
          (focusLeftBehind(element) ||
            (heldFocus && document.activeElement === focusBeforeOpen))
        ) {
          ;(returnFocus.current ?? trigger.current)?.focus({ preventScroll: true })
        }
        if (!opening) {
          returnFocus.current = null
          focusBeforeOpen = null
        }
        const finish = () =>
          void animationsFinished(element).then(() => {
            if (generation.current !== current) return
            if (!opening) element.removeAttribute('data-one-exiting')
            callbacks.current.onOpenChangeComplete?.(opening)
          })
        if (!opening && element.hasAttribute('data-one-exiting')) {
          void getComputedStyle(element).opacity
          finish()
        } else {
          finish()
        }
      }

      // chromium's native popover="auto" light-dismiss fires on Escape even while
      // an IME composition is active unless keydown is default-prevented
      const onKeyDown = (event: KeyboardEvent) => {
        if (event.key === 'Escape' && (event.isComposing || event.keyCode === 229)) {
          event.preventDefault()
        }
      }

      element.addEventListener('beforetoggle', onBeforeToggle)
      element.addEventListener('toggle', onToggle)
      element.addEventListener('keydown', onKeyDown)
      return () => {
        element.removeEventListener('beforetoggle', onBeforeToggle)
        element.removeEventListener('toggle', onToggle)
        element.removeEventListener('keydown', onKeyDown)
      }
    },
    [place],
  )

  return useMemo(
    () => ({
      open,
      sheet,
      closeSheet,
      sheetSettled,
      side: placement?.side,
      align: placement?.align,
      triggerId,
      setTriggerId,
      popupId,
      setPopupId,
      anchorName,
      triggerRef: trigger,
      popupRef,
      place,
      setReturnFocus,
      setPending,
      show,
      close,
      holdThroughLift,
    }),
    [
      open,
      sheet,
      closeSheet,
      sheetSettled,
      placement,
      triggerId,
      popupId,
      anchorName,
      popupRef,
      place,
      setReturnFocus,
      setPending,
      show,
      close,
      holdThroughLift,
    ],
  )
}

// WebKit drops a closing popup's position fallback and its shift to fit, so the
// popup is held where it was drawn for its exit motion. ui.css holds it from an
// attribute, so the app's own inline placement, even one changed while the
// popup is closed, is never written over
function pin(element: HTMLElement) {
  const { left, top } = laidOutRect(element)
  element.style.setProperty('--one-pinned-top', `${top}px`)
  element.style.setProperty('--one-pinned-left', `${left}px`)
  element.setAttribute('data-one-pinned', '')
}

function unpin(element: HTMLElement) {
  element.removeAttribute('data-one-pinned')
  element.style.removeProperty('--one-pinned-top')
  element.style.removeProperty('--one-pinned-left')
}

const POSITION_AREA: Record<PopupSide, Record<PopupAlign, string>> = {
  top: {
    start: 'block-start span-inline-end',
    center: 'block-start',
    end: 'block-start span-inline-start',
  },
  bottom: {
    start: 'block-end span-inline-end',
    center: 'block-end',
    end: 'block-end span-inline-start',
  },
  'inline-start': {
    start: 'inline-start span-block-end',
    center: 'inline-start',
    end: 'inline-start span-block-start',
  },
  'inline-end': {
    start: 'inline-end span-block-end',
    center: 'inline-end',
    end: 'inline-end span-block-start',
  },
}

const COLLISION_PADDING = 5

export type PopupPlacement = {
  side: PopupSide
  align: PopupAlign
  sideOffset?: number
  alignOffset?: number
  collisionPadding?: number
  flip?: boolean
}

// the declarations that place a popup against its anchor, flipping to fit. on the
// cross axis the margin keeps collisionPadding from the viewport on each side the
// popup extends toward, and moves it alignOffset from the edge it aligns to
export function placementStyle(
  anchorName: string,
  {
    side,
    align,
    sideOffset = 0,
    alignOffset = 0,
    collisionPadding = COLLISION_PADDING,
    flip = true,
  }: PopupPlacement,
): CSSProperties {
  // a centered popup moves by half the difference between its margins, so its
  // offset goes on one side alone and neither margin turns negative
  const start =
    align === 'start'
      ? alignOffset
      : collisionPadding + (align === 'center' ? Math.max(0, 2 * alignOffset) : 0)
  const end =
    align === 'end'
      ? alignOffset
      : collisionPadding + (align === 'center' ? Math.max(0, -2 * alignOffset) : 0)
  const cross =
    side === 'inline-start' || side === 'inline-end'
      ? { marginInline: sideOffset, marginBlockStart: start, marginBlockEnd: end }
      : { marginBlock: sideOffset, marginInlineStart: start, marginInlineEnd: end }
  return {
    ...(process.env.VITE_NATIVE === '1' && { position: 'fixed', width: 'max-content' }),
    inset: 'auto',
    ...cross,
    positionAnchor: anchorName,
    positionArea: POSITION_AREA[side][align],
    // after the flips, a popup that fits on no side is held inside the viewport
    // under or over its anchor (--one-popup-contain in ui.css); the native core
    // has no named tries
    positionTryFallbacks: !flip
      ? 'none'
      : process.env.VITE_NATIVE === '1'
        ? 'flip-block, flip-inline, flip-block flip-inline'
        : 'flip-block, flip-inline, flip-block flip-inline, --one-popup-contain, --one-popup-contain flip-block',
    '--one-collision-padding': `${collisionPadding}px`,
  }
}

// the state every popup part writes as data attributes
export function popupStateAttributes(
  engine: Pick<PopoverEngine<never>, 'open' | 'side' | 'align'>,
) {
  return {
    open: engine.open,
    closed: !engine.open,
    side: engine.side,
    align: engine.align,
  }
}
