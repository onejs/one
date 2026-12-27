import './primitives/sheetInset.web.css'
import {
  createContext,
  useCallback,
  useContext,
  useEffect,
  useId,
  useInsertionEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type MouseEvent,
  type PointerEvent,
  type ReactNode,
  type RefObject,
} from 'react'
import { renderPart, stateAttributes, type PartProps } from './parts'
import { changeDetails, type ChangeDetails } from './primitives/changeDetails'
import { useCompactWidth } from './primitives/compactWidth'
import { focusLeftBehind, focusTarget, focusUsable, tabbables } from './primitives/focus'
import { pressedByTouch, trackInputModality } from './primitives/inputModality'
import { lockPage } from './primitives/scrollLock'
import {
  readSheetInsets,
  SHEET_INSET_SIDES,
  sheetInsetStyle,
  type SheetInset,
} from './primitives/sheetInset'
import {
  editable,
  holdForKeyboard,
  trackKeyboardOverlap,
  type KeyboardOverlap,
} from './primitives/softKeyboard'
import {
  tintToolbar as tintToolbarFrom,
  TOOLBAR_EDGE_CSS,
  TOOLBAR_EDGE_HEIGHT,
} from './primitives/toolbarTint'
import { animationsFinished } from './primitives/transitions'
import type { CSSProperties } from '../jsx'
import type { SheetProps } from '../platform/generated/sheetTypes'

// a dialog on the platform's `dialog` element. modal, the browser owns the top
// layer, inertness outside it, Escape and focus return; `modal={false}`, as in
// Base UI, leaves the page behind live and only the popup takes pointer events. it presents as a
// centered card or as a bottom sheet. the sheet is one scroll-snap scroller,
// so the browser owns drag, momentum and the hand-off between moving the sheet
// and scrolling its content. switching presentation re-parents nothing. a
// card's enter and exit are the app's css: `@starting-style` and a discrete
// `display` and `overlay` transition on the dialog. a sheet slides over its own
// height, from wherever a keyboard has lifted it, and stays in from each edge by
// its `inset`.

export type { SheetInset, SheetInsetSide, SheetInsetValue } from './primitives/sheetInset'

export type DialogOpenChangeReason =
  | 'trigger-press'
  | 'escape-key'
  | 'outside-press'
  | 'close-press'
  | 'swipe'
export type DialogChangeDetails = ChangeDetails<DialogOpenChangeReason>
export type DialogPresentation = 'card' | 'sheet' | 'cover' | 'adaptive'
type ResolvedPresentation = Exclude<DialogPresentation, 'adaptive'>
export type DialogState = {
  open: boolean
  presentation: ResolvedPresentation
  // inside another dialog, and with another dialog open inside this one, as in Base UI
  nested: boolean
  nestedDialogOpen: boolean
}

type DialogContextValue = DialogState & {
  modal: boolean
  mounted: boolean
  nestedOpenDialogs: number
  // a nested dialog adds itself and those open inside it, and takes them back on close
  onNestedDialogOpen: (change: number) => void
  popupOpenInside: () => boolean
  setTrigger: (node: HTMLElement | null) => void
  snapPoints: readonly number[] | undefined
  defaultSnapPoint: number | undefined
  inset: SheetInset | undefined
  initialFocus: 'first' | 'popup'
  titleId: string | undefined
  descriptionId: string | undefined
  setTitleId: (id: string | undefined) => void
  setDescriptionId: (id: string | undefined) => void
  setViewport: (node: HTMLElement | null) => void
  backdropRef: RefObject<HTMLElement | null>
  setScroller: (node: HTMLDivElement | null) => void
  setPopup: (node: HTMLElement | null) => void
  scrollPopupIntoView: () => void
  requestClose: (reason: DialogOpenChangeReason, event?: Event) => DialogChangeDetails
  requestOpen: (event: Event) => void
}

// a dialog opened by touch raises no keyboard
trackInputModality()

const DialogContext = createContext<DialogContextValue | null>(null)

function useDialogContext(part: string) {
  const context = useContext(DialogContext)
  if (!context) throw new Error(`Dialog.${part} must render inside Dialog.Root`)
  return context
}

// the presentation of the enclosing dialog, `card` outside one
export function useDialogPresentation(): ResolvedPresentation {
  return useContext(DialogContext)?.presentation ?? 'card'
}

// returns a sheet whose content was scrolled back to the top of its panel, so a
// pane swapped in place shows its header. a card scrolls nothing.
export function useDialogScrollIntoView() {
  return useContext(DialogContext)?.scrollPopupIntoView ?? scrollNothing
}
const scrollNothing = () => {}

function state(context: DialogContextValue): DialogState {
  return {
    open: context.open,
    presentation: context.presentation,
    nested: context.nested,
    nestedDialogOpen: context.nestedDialogOpen,
  }
}

function nestingAttributes(context: DialogContextValue) {
  return stateAttributes({
    nested: context.nested,
    nestedDialogOpen: context.nestedDialogOpen,
  })
}

const DISMISSED_BACKDROP = 'data-one-sheet-backdrop-dismissed'

// a select's list or a menu open inside the dialog takes the press or Escape that closes it
const POPUP_OPEN = '[popover=""]:popover-open,[popover="auto"]:popover-open'
// and a tooltip shown inside it takes the Escape that hides it
const ESCAPE_TAKER = `${POPUP_OPEN},[role="tooltip"]:popover-open`

function attributes(context: DialogContextValue) {
  return stateAttributes({
    open: context.open,
    closed: !context.open,
    presentation: context.presentation,
  })
}

export type DialogRootProps = {
  open: boolean
  onOpenChange: (open: boolean, details: DialogChangeDetails) => void
  onOpenChangeComplete?: (open: boolean) => void
  presentation?: DialogPresentation
  modal?: boolean
  // sheet detents, each a fraction of the viewport height up to 1 or pixels
  // above it. without any, the sheet fits its content up to its top inset.
  snapPoints?: readonly number[]
  // an initial detent from snapPoints. the largest detent opens by default.
  defaultSnapPoint?: number
  // how far the sheet stays from the screen's edges: pixels or a CSS length for
  // every side, or one per side. a side left out keeps the app's
  // `--sheet-inset-*`, and no inset there attaches the sheet to that edge
  inset?: SheetInset
  // `popup` focuses the popup itself instead of its first focusable element
  initialFocus?: 'first' | 'popup'
  children: ReactNode
}

export function Root({
  open,
  onOpenChange,
  onOpenChangeComplete,
  presentation: requestedPresentation = 'card',
  modal = true,
  snapPoints,
  defaultSnapPoint,
  inset,
  initialFocus = 'first',
  children,
}: DialogRootProps) {
  const adaptive = requestedPresentation === 'adaptive'
  const compact = useCompactWidth(adaptive)
  const presentation =
    requestedPresentation === 'adaptive'
      ? compact
        ? 'sheet'
        : 'card'
      : requestedPresentation
  // the dialog stays mounted while its exit runs
  const [mounted, setMounted] = useState(open)
  if (open && !mounted) setMounted(true)
  const [titleId, setTitleId] = useState<string>()
  const [descriptionId, setDescriptionId] = useState<string>()
  const viewportRef = useRef<HTMLElement>(null)
  const backdropRef = useRef<HTMLElement>(null)
  const scrollerRef = useRef<HTMLDivElement>(null)
  const popupRef = useRef<HTMLElement>(null)
  const triggerRef = useRef<HTMLElement>(null)
  const openerRef = useRef<HTMLElement | null>(null)
  const parent = useContext(DialogContext)
  const nested = parent != null
  const onParentNested = parent?.onNestedDialogOpen
  const [nestedOpenDialogs, setNestedOpenDialogs] = useState(0)
  const onNestedDialogOpen = useCallback(
    (change: number) => setNestedOpenDialogs((count) => count + change),
    [],
  )
  useLayoutEffect(() => {
    if (!onParentNested || !open) return
    onParentNested(nestedOpenDialogs + 1)
    return () => onParentNested(-(nestedOpenDialogs + 1))
  }, [onParentNested, open, nestedOpenDialogs])
  // the page is locked, and held where the lock put it, for as long as the dialog
  // is open: a leaving dialog has already given the page back its scroll offset
  useLayoutEffect(() => {
    if (!open || !modal || process.env.VITE_NATIVE === '1') return
    const unlock = lockPage()
    const viewport = viewportRef.current
    const release = viewport
      ? holdForKeyboard(viewport, () => popupRef.current)
      : undefined
    return () => {
      release?.()
      unlock()
    }
  }, [open, modal])
  const latest = useRef({
    open,
    onOpenChange,
    onOpenChangeComplete,
    presentation,
    modal,
    nestedOpenDialogs,
    initialFocus,
    defaultSnapPoint,
  })
  useLayoutEffect(() => {
    latest.current = {
      open,
      onOpenChange,
      onOpenChangeComplete,
      presentation,
      modal,
      nestedOpenDialogs,
      initialFocus,
      defaultSnapPoint,
    }
  })
  const show = useCallback((dialog: HTMLDialogElement) => {
    if (latest.current.modal) dialog.showModal()
    else dialog.show()
  }, [])
  const generation = useRef(0)
  // what the commit asks for: a cleanup that still finds it open is a hidden screen's
  // (a paused Activity runs every layout cleanup) or an unmount, never a close.
  // insertion effects run before a commit's layout cleanups and stay through a hide
  const renderedOpen = useRef(open)
  useInsertionEffect(() => {
    renderedOpen.current = open
  }, [open])
  // the close a hide makes is no request to close
  const closedForHide = useRef(false)
  const sheetEnteringRef = useRef(false)
  const sheetExitingRef = useRef(false)
  const sheetMotionRef = useRef<Animation[]>([])
  const overlapRef = useRef<KeyboardOverlap>({ inset: 0, top: 0 })
  const occludedRef = useRef(0)
  const restingGapRef = useRef(0)
  const liftRef = useRef(0)
  // the color of a sheet that rests on the bottom edge runs on under Safari's
  // toolbar while the sheet covers that edge. one docked onto a keyboard has the
  // keyboard over the toolbar, and floats again once the keyboard has gone
  const tintToolbar = useCallback(() => {
    const dialog = viewportRef.current
    const scroller = scrollerRef.current
    const popup = popupRef.current
    const edge = scroller?.previousElementSibling
    if (
      !scroller ||
      !(edge instanceof HTMLElement) ||
      !edge.hasAttribute('data-one-sheet-edge')
    )
      return
    const covers =
      latest.current.presentation === 'sheet' &&
      dialog instanceof HTMLDialogElement &&
      dialog.open &&
      restingGapRef.current < 0.5 &&
      scroller.scrollTop > TOOLBAR_EDGE_HEIGHT
    tintToolbarFrom(edge, covers ? popup : null)
  }, [])
  // an inset sheet shows through a window that ends at its bottom gap, so at a
  // lower detent the rest of the panel stays out of the gap. the window stays put
  // while the sheet moves between detents, and below the lowest it goes down with
  // the sheet, which leaves whole. the dim behind lightens as the sheet is dragged
  // away, from the opacity the app gave it
  const lowestRef = useRef(0)
  const dropRef = useRef(0)
  const dimRef = useRef(1)
  const followScroll = useCallback(() => {
    const scroller = scrollerRef.current
    if (!scroller) return
    const lowest = lowestRef.current
    const drop = Math.max(0, lowest - scroller.scrollTop)
    if (drop !== dropRef.current) {
      const backdrop = backdropRef.current
      if (backdrop && drop === 0) backdrop.style.opacity = ''
      // an entering or leaving sheet fades the dim itself
      else if (backdrop && !sheetEnteringRef.current && !sheetExitingRef.current) {
        if (dropRef.current === 0)
          dimRef.current = Number(getComputedStyle(backdrop).opacity)
        const factor = lowest > 0 ? Math.max(0, 1 - drop / lowest) : 0
        backdrop.style.opacity = `${dimRef.current * factor}`
      }
      dropRef.current = drop
      scroller.style.setProperty('--one-sheet-drop', `${drop}px`)
    }
    tintToolbar()
  }, [tintToolbar])
  // where a sheet sits: in from each edge by its inset, and raised above an
  // on-screen keyboard until its top meets the top of what stays visible. `instant`
  // places it without the lift's own motion, for a sheet about to slide in
  const layoutSheet = useCallback(
    (instant = false) => {
      const viewport = viewportRef.current
      const scroller = scrollerRef.current
      const popup = popupRef.current
      if (!viewport || !scroller || !popup) return
      // a leaving sheet keeps the place it leaves from while the keyboard drops
      if (latest.current.presentation !== 'sheet' || sheetExitingRef.current) return
      const insets = readSheetInsets(viewport)
      const { inset: keyboard, top: visualTop } = overlapRef.current
      const gap = keyboard > 0 ? insets.keyboard : insets.bottom
      const attached = gap < 0.5
      restingGapRef.current = insets.bottom
      const openPoint = () =>
        Math.min(
          sheetReach(scroller),
          scroller.scrollHeight - scroller.clientHeight - occludedRef.current,
        )
      // resting on its open point, it stays there when what lies below it changes
      const resting = Math.abs(scroller.scrollTop - openPoint()) < 1
      const inset = {
        top: insets.top > 0,
        right: insets.right > 0,
        bottom: !attached,
        left: insets.left > 0,
      }
      for (const part of [viewport, popup]) {
        for (const side of SHEET_INSET_SIDES)
          part.toggleAttribute(`data-inset-${side}`, inset[side])
        part.toggleAttribute('data-keyboard', keyboard > 0)
      }
      scroller.toggleAttribute('data-attached', attached)
      scroller.style.setProperty('--one-sheet-inset-top', `${insets.top}px`)
      scroller.style.setProperty('--one-sheet-inset-right', `${insets.right}px`)
      scroller.style.setProperty('--one-sheet-inset-bottom', `${gap}px`)
      scroller.style.setProperty('--one-sheet-inset-left', `${insets.left}px`)
      scroller.style.setProperty(
        '--one-sheet-below',
        attached ? '0px' : `calc(${SHEET_BLEED} + ${gap}px)`,
      )
      // the window takes the panel's sides and its bottom corners
      const panel = getComputedStyle(popup)
      const right = scroller.clientWidth - popup.offsetLeft - popup.offsetWidth
      scroller.style.setProperty('--one-sheet-panel-left', `${popup.offsetLeft}px`)
      scroller.style.setProperty('--one-sheet-panel-right', `${right}px`)
      scroller.style.setProperty(
        '--one-sheet-panel-radius',
        `${panel.borderBottomRightRadius} ${panel.borderBottomLeftRadius}`,
      )
      if (resting) scroller.scrollTop = openPoint()
      // the sheet shows as much of itself as the scroller has scrolled up
      const shown = Math.min(sheetReach(scroller), scroller.scrollTop)
      const room =
        document.documentElement.clientHeight - shown - Math.max(visualTop, insets.top)
      const lift = Math.max(0, Math.min(keyboard, room))
      // what the keyboard still covers of a sheet that can rise no further scrolls into view
      occludedRef.current = keyboard - lift
      scroller.style.setProperty('--one-sheet-occluded', `${occludedRef.current}px`)
      const liftChanged = lift !== liftRef.current
      liftRef.current = lift
      if (instant && liftChanged) scroller.style.transition = 'none'
      if (liftChanged) viewport.style.setProperty('--one-sheet-lift', `${lift}px`)
      if (instant && liftChanged) {
        void scroller.offsetHeight
        scroller.style.transition = ''
      }
      lowestRef.current = Math.min(
        openPoint(),
        ...Array.from(
          scroller.querySelectorAll<HTMLElement>('[data-snap-point]'),
          (marker) => marker.offsetTop,
        ),
      )
      followScroll()
    },
    [followScroll],
  )
  // the dialog keeps its card centered in, and its sheet above, the part of the
  // screen the keyboard leaves visible
  const setViewport = useCallback(
    (node: HTMLElement | null) => {
      viewportRef.current = node
      if (!node) return
      const untrack = trackKeyboardOverlap((overlap) => {
        overlapRef.current = overlap
        node.style.setProperty('--one-keyboard-inset', `${overlap.inset}px`)
        node.style.setProperty('--one-visual-top', `${overlap.top}px`)
        layoutSheet()
      })
      // an inset written in viewport units or behind a media query follows the window
      const resized = () => layoutSheet()
      window.addEventListener('resize', resized)
      return () => {
        untrack()
        window.removeEventListener('resize', resized)
        viewportRef.current = null
      }
    },
    [layoutSheet],
  )
  const setScroller = useCallback((node: HTMLDivElement | null) => {
    scrollerRef.current = node
  }, [])
  const setPopup = useCallback((node: HTMLElement | null) => {
    popupRef.current = node
  }, [])
  const setTrigger = useCallback((node: HTMLElement | null) => {
    triggerRef.current = node
  }, [])
  const popupOpenInside = useCallback(
    () => viewportRef.current?.querySelector(POPUP_OPEN) != null,
    [],
  )
  const scrollPopupIntoView = useCallback(() => {
    const scroller = scrollerRef.current
    const popup = popupRef.current
    if (latest.current.presentation !== 'sheet' || !scroller || !popup) return
    if (scroller.scrollTop > popup.offsetTop) scroller.scrollTo({ top: popup.offsetTop })
  }, [])

  const requestClose = useCallback((reason: DialogOpenChangeReason, event?: Event) => {
    const details = changeDetails(reason, event)
    latest.current.onOpenChange(false, details)
    return details
  }, [])

  const requestOpen = useCallback((event: Event) => {
    latest.current.onOpenChange(true, changeDetails('trigger-press', event))
  }, [])

  useLayoutEffect(() => {
    const dialog = viewportRef.current
    if (!mounted || !(dialog instanceof HTMLDialogElement)) return
    const run = ++generation.current
    const scroller = scrollerRef.current
    const sheet = latest.current.presentation === 'sheet'
    const reducedMotion =
      typeof window !== 'undefined' &&
      window.matchMedia('(prefers-reduced-motion: reduce)').matches
    const backdrop = backdropRef.current
    const stopSheetMotion = () => {
      for (const motion of sheetMotionRef.current) motion.cancel()
      sheetMotionRef.current = []
    }
    // the sheet's own motion rides `transform`, and a keyboard's lift `translate`,
    // so a sheet rising with a keyboard or leaving from above one moves as one
    const slide = (from: number, to: number, timing: KeyframeAnimationOptions) => {
      if (!scroller) return undefined
      const motion = scroller.animate(
        { transform: [`translate3d(0, ${from}px, 0)`, `translate3d(0, ${to}px, 0)`] },
        timing,
      )
      sheetMotionRef.current.push(motion)
      // a field holding focus brings a keyboard up as the sheet enters, or lets one
      // down as it leaves
      if (overlapRef.current.inset > 0 || editable(document.activeElement))
        runOnFrames(motion)
      return motion
    }
    const dim = () => (backdrop ? Number(getComputedStyle(backdrop).opacity) : 0)

    if (open) {
      backdrop?.removeAttribute(DISMISSED_BACKDROP)
      sheetExitingRef.current = false
      const entered = () => {
        if (run !== generation.current) return
        sheetEnteringRef.current = false
        stopSheetMotion()
        latest.current.onOpenChangeComplete?.(true)
      }
      // a sheet reopened while leaving turns around from where it is
      const enterSheet = (from: number, dimmed: number) => {
        stopSheetMotion()
        if (reducedMotion) return entered()
        sheetEnteringRef.current = true
        // the dim eases to the opacity the app gave it
        if (backdrop)
          sheetMotionRef.current.push(
            backdrop.animate([{ opacity: dimmed }, {}], {
              duration: 240,
              easing: 'ease-out',
            }),
          )
        void slide(from, 0, SHEET_ENTER)?.finished.then(entered, () => {})
      }

      // a dialog still open is one reopened while its sheet was leaving
      if (!dialog.open) {
        closedForHide.current = false
        const opener = document.activeElement
        openerRef.current =
          opener instanceof HTMLElement && opener !== document.body ? opener : null
        // a frame the person is not in opens its dialog without taking focus from the
        // page around it. showModal() focuses by itself, except into an inert dialog
        const unfocusedFrame = window.parent !== window && !document.hasFocus()
        if (unfocusedFrame) dialog.inert = true
        show(dialog)
        if (unfocusedFrame) dialog.inert = false
        const popup = popupRef.current
        const first = popup ? focusTarget(popup) : undefined
        // opened by touch, a field that did not ask for focus stays unfocused, so
        // no keyboard rises over the dialog unasked, as in Base UI
        const unasked =
          pressedByTouch() && editable(first ?? null) && !first?.matches('[autofocus]')
        const initial =
          latest.current.initialFocus === 'popup' || unasked ? popup : (first ?? popup)
        // focus never scrolls: a focused control below a detent would jump the scroller
        if (!unfocusedFrame) initial?.focus({ preventScroll: true })
        if (sheet && scroller && popup) {
          layoutSheet(true)
          const detent = latest.current.defaultSnapPoint
          const target =
            detent === undefined
              ? popup
              : (scroller.querySelector<HTMLElement>(`[data-snap-point="${detent}"]`) ??
                popup)
          scroller.scrollTop = target.offsetTop
          if (detent !== undefined) {
            const height = Math.min(sheetReach(scroller), scroller.scrollTop)
            scroller.style.setProperty('--one-sheet-visible-height', `${height}px`)
          }
          if (overlapRef.current.inset > 0) {
            layoutSheet(true)
          } else {
            lowestRef.current = Math.min(
              Math.min(
                sheetReach(scroller),
                scroller.scrollHeight - scroller.clientHeight,
              ),
              ...Array.from(
                scroller.querySelectorAll<HTMLElement>('[data-snap-point]'),
                (marker) => marker.offsetTop,
              ),
            )
            followScroll()
          }
          enterSheet(sheetTravel(scroller), 0)
        } else {
          void animationsFinished(dialog).then(() => {
            if (run === generation.current) latest.current.onOpenChangeComplete?.(true)
          })
        }
      } else if (sheet && scroller) {
        const from = offsetY(scroller)
        const dimmed = dim()
        layoutSheet(true)
        enterSheet(from, dimmed)
      } else {
        // card or cover reopened while its exit transition was still running
        void animationsFinished(dialog).then(() => {
          if (run === generation.current) latest.current.onOpenChangeComplete?.(true)
        })
      }
      return () => {
        sheetEnteringRef.current = false
        // a hidden screen leaves the top layer, so the page it covers takes input; the
        // next run opens it again when the screen shows with open still true
        if (renderedOpen.current && dialog.open) {
          closedForHide.current = true
          dialog.close()
        }
      }
    }

    const close = () => {
      if (run !== generation.current) return
      // webkit can drop the filled fade when the dialog leaves the top layer
      if (sheet) backdropRef.current?.setAttribute(DISMISSED_BACKDROP, '')
      dialog.close()
      tintToolbar()
      // webkit leaves a clicked button unfocused, and a dialog that is not modal
      // gives nothing back, so focus left on the page or the dialog below goes to
      // what held it before the dialog opened, else the trigger, as in Base UI
      if (focusLeftBehind(dialog)) {
        const opener = openerRef.current
        openerRef.current = null
        const target =
          opener && !dialog.contains(opener) && opener.isConnected && focusUsable(opener)
            ? opener
            : triggerRef.current
        target?.focus({ preventScroll: true })
      }
      setMounted(false)
      latest.current.onOpenChangeComplete?.(false)
    }
    const popup = popupRef.current
    if (sheet && scroller && popup && dialog.open) {
      sheetExitingRef.current = true
      if (scroller.scrollTop > 1 && !reducedMotion) {
        const from = offsetY(scroller)
        const dimmed = dim()
        stopSheetMotion()
        if (backdrop)
          sheetMotionRef.current.push(
            backdrop.animate([{ opacity: dimmed }, { opacity: 0 }], {
              duration: 200,
              easing: 'ease-in',
              fill: 'forwards',
            }),
          )
        void slide(from, from + sheetTravel(scroller), {
          ...SHEET_EXIT,
          fill: 'forwards',
        })?.finished.then(close, () => {})
        endEditing(dialog, popup)
        return
      }
      endEditing(dialog, popup)
    } else if (!sheet && dialog.open && !reducedMotion) {
      // keep the dialog in the top layer until its backdrop and popup exit
      // transitions finish; WebKit drops top-layer elements to display:none
      // immediately on dialog.close(), skipping exit animations
      if (popup) void getComputedStyle(popup).opacity
      if (backdrop) void getComputedStyle(backdrop).opacity
      void animationsFinished(dialog).then(close)
      return
    }
    close()
  }, [open, mounted, layoutSheet, followScroll, tintToolbar, show])

  // a presentation change while open keeps the content and moves the sheet to
  // its top detent
  useLayoutEffect(() => {
    const scroller = scrollerRef.current
    if (!latest.current.open || presentation !== 'sheet' || !scroller) return
    const dialog = viewportRef.current
    if (!(dialog instanceof HTMLDialogElement) || !dialog.open) return
    layoutSheet(true)
    scroller.scrollTop = popupRef.current?.offsetTop ?? 0
    layoutSheet(true)
  }, [presentation, layoutSheet])

  // the open prop decides; Escape asks. the browser may also close without a
  // cancelable event (a repeated Escape with no user activation between), so a
  // refused close reopens.
  useEffect(() => {
    const dialog = viewportRef.current
    if (!mounted || !(dialog instanceof HTMLDialogElement)) return
    // the Escape that closes a popup or tooltip inside it is theirs, though webkit
    // also cancels the dialog with it
    let escapeForPopup = false
    const onEscape = (event: KeyboardEvent) => {
      if (event.key === 'Escape')
        escapeForPopup = dialog.querySelector(ESCAPE_TAKER) != null
    }
    const onCancel = (event: Event) => {
      event.preventDefault()
      if (!escapeForPopup) requestClose('escape-key', event)
      escapeForPopup = false
    }
    const onClose = (event: Event) => {
      if (closedForHide.current || !latest.current.open) return
      if (escapeForPopup || requestClose('escape-key', event).canceled) show(dialog)
      escapeForPopup = false
    }
    // the browser sends no cancel to a dialog that is not modal
    const onKeyDown = (event: KeyboardEvent) => {
      if (
        event.key === 'Tab' &&
        latest.current.modal &&
        latest.current.open &&
        latest.current.nestedOpenDialogs === 0 &&
        !event.defaultPrevented
      ) {
        const stops = tabbables(dialog)
        if (stops.length === 0) {
          event.preventDefault()
          popupRef.current?.focus({ preventScroll: true })
          return
        }
        const active = document.activeElement
        const first = stops[0]
        const last = stops[stops.length - 1]
        if (event.shiftKey) {
          if (
            active === first ||
            !(active instanceof Node) ||
            !dialog.contains(active) ||
            active === popupRef.current
          ) {
            event.preventDefault()
            last.focus({ preventScroll: true })
          }
        } else if (
          active === last ||
          !(active instanceof Node) ||
          !dialog.contains(active)
        ) {
          event.preventDefault()
          first.focus({ preventScroll: true })
        }
        return
      }
      if (
        event.key !== 'Escape' ||
        latest.current.modal ||
        event.defaultPrevented ||
        escapeForPopup
      )
        return
      event.preventDefault()
      requestClose('escape-key', event)
    }
    const onFocusIn = (event: FocusEvent) => {
      if (
        !latest.current.modal ||
        !latest.current.open ||
        latest.current.nestedOpenDialogs > 0
      )
        return
      const target = event.target
      if (target instanceof Node && dialog.contains(target)) return
      const popup = popupRef.current
      const fallback = (popup ? focusTarget(popup) : undefined) ?? popup
      fallback?.focus({ preventScroll: true })
    }
    dialog.addEventListener('keydown', onEscape, true)
    dialog.addEventListener('cancel', onCancel)
    dialog.addEventListener('close', onClose)
    document.addEventListener('keydown', onKeyDown)
    document.addEventListener('focusin', onFocusIn)
    return () => {
      dialog.removeEventListener('keydown', onEscape, true)
      dialog.removeEventListener('cancel', onCancel)
      dialog.removeEventListener('close', onClose)
      document.removeEventListener('keydown', onKeyDown)
      document.removeEventListener('focusin', onFocusIn)
    }
  }, [mounted, requestClose, show])

  // a drag that settles the sheet on its closed point asks to close
  useEffect(() => {
    const scroller = scrollerRef.current
    if (!mounted || presentation !== 'sheet' || !scroller) return
    const onEnd = (event: Event) => {
      // a sheet settled on another detent has other room to rise above a keyboard
      layoutSheet()
      if (sheetEnteringRef.current || !latest.current.open || scroller.scrollTop > 1)
        return
      const details = requestClose('swipe', event)
      if (details.canceled)
        scroller.scrollTo({ top: popupRef.current?.offsetTop ?? 0, behavior: 'smooth' })
    }
    scroller.addEventListener('scrollend', onEnd)
    scroller.addEventListener('scroll', followScroll, { passive: true })
    return () => {
      scroller.removeEventListener('scrollend', onEnd)
      scroller.removeEventListener('scroll', followScroll)
    }
  }, [mounted, presentation, requestClose, layoutSheet, followScroll])

  const value = useMemo<DialogContextValue>(
    () => ({
      open,
      presentation,
      nested,
      nestedDialogOpen: nestedOpenDialogs > 0,
      nestedOpenDialogs,
      onNestedDialogOpen,
      popupOpenInside,
      setTrigger,
      modal,
      mounted,
      snapPoints,
      defaultSnapPoint,
      inset,
      initialFocus,
      titleId,
      descriptionId,
      setTitleId,
      setDescriptionId,
      setViewport,
      backdropRef,
      setScroller,
      setPopup,
      scrollPopupIntoView,
      requestClose,
      requestOpen,
    }),
    [
      nested,
      nestedOpenDialogs,
      onNestedDialogOpen,
      popupOpenInside,
      setTrigger,
      open,
      presentation,
      modal,
      mounted,
      snapPoints,
      defaultSnapPoint,
      inset,
      initialFocus,
      titleId,
      descriptionId,
      setViewport,
      setScroller,
      setPopup,
      scrollPopupIntoView,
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
      ref: context.setTrigger,
      type: 'button',
      'aria-haspopup': 'dialog',
      'aria-expanded': context.open,
      onClick: (event) => context.requestOpen(event.nativeEvent),
      ...attributes(context),
    },
    props,
    'dialog.trigger',
  )
}

// a sheet enters and leaves as UIKit presents one: a critically damped spring
// from rest, so it starts gently, covers most of the way early and never
// overshoots. a curve that starts at full speed would carry a sheet leaving from
// above a keyboard behind it within two frames. `settle` is how far through the
// spring's decay the duration runs
function spring(settle: number) {
  const steps = 32
  const at = (step: number) => {
    const phase = (step / steps) * settle
    return 1 - (1 + phase) * Math.exp(-phase)
  }
  const end = at(steps)
  return `linear(${Array.from({ length: steps + 1 }, (_, step) => (at(step) / end).toFixed(4)).join(',')})`
}
const SHEET_ENTER = { duration: 500, easing: spring(9.2) }
// softer, so a sheet leaving from above a keyboard goes down with it and not
// ahead of it, and cut off once the sheet has left the screen, so the page behind
// is live again as soon as it has
const SHEET_EXIT = { duration: 320, easing: spring(3.5) }

// an attached sheet's surface runs on this far past the bottom edge, as Tamagui's
// sheet background and Base UI's and Vaul's bleed do, so nothing behind it shows
// through an on-screen keyboard's rounded, translucent glass, under the browser's
// toolbar or past a rubber-band overscroll. it is the panel's own bottom border,
// transparent over its background, so the surface has no seam and needs no color
// 420px covers any iOS keyboard + rubber-band overscroll + Safari bottom toolbar
// without forcing WebKit to allocate a 200vh 3x-DPR GPU backing layer on every open
const SHEET_BLEED = '420px'

// the UA styles a modal dialog's ::backdrop, which inline style cannot reach.
// a sheet rises above an on-screen keyboard by its lift. it rides `translate`,
// apart from the `transform` its enter and exit animate. WebKit reports the
// keyboard once as it starts to rise, so the lift eases alongside it
const DIALOG_CSS =
  TOOLBAR_EDGE_CSS +
  '[data-one-ui-dialog]::backdrop{background:transparent}' +
  `[${DISMISSED_BACKDROP}]{opacity:0!important;transition-property:none!important}` +
  '[data-one-sheet-scroller]{translate:0 calc(-1 * var(--one-sheet-lift, 0px));' +
  'transition:translate 250ms cubic-bezier(0.32, 0.72, 0, 1)}' +
  `[data-one-sheet-scroller][data-attached]>[data-one-sheet-popup]{border-bottom:${SHEET_BLEED} solid transparent!important}` +
  '[data-one-sheet-scroller]:not([data-attached]){clip-path:inset(-100vh ' +
  'var(--one-sheet-panel-right, 0px) ' +
  'calc(var(--one-sheet-below, 0px) + var(--one-sheet-occluded, 0px) - var(--one-sheet-drop, 0px)) ' +
  'var(--one-sheet-panel-left, 0px) round 0 0 var(--one-sheet-panel-radius, 0px))}'

// the most of itself a sheet shows: its scroller without the bleed below the screen
function sheetReach(scroller: HTMLElement) {
  const closed = scroller.firstElementChild
  return closed instanceof HTMLElement ? closed.offsetHeight : scroller.clientHeight
}

// from the panel's top to off the screen. Safari's toolbar floats over the page
// below the layout viewport, so off screen lies beyond that viewport's edge
// how much of the sheet stands above the bottom of the screen: its scroll offset,
// raised by a keyboard's lift, less what its own motion still holds it down by
function sheetShown(scroller: HTMLElement) {
  const [, lifted = '0'] = getComputedStyle(scroller).translate.split(' ')
  return scroller.scrollTop - (parseFloat(lifted) || 0) - offsetY(scroller)
}
function sheetTravel(scroller: HTMLElement) {
  const viewport = document.documentElement.clientHeight
  const beyond = Math.min(160, Math.max(0, window.outerHeight - viewport))
  return Math.max(0, sheetShown(scroller)) + beyond
}

// a keyboard coming up or going down stalls the screen for several frames, and
// a motion on the clock would be most of the way through when it shows again. on
// frames instead, it waits a stall out and carries on from where it was
function runOnFrames(motion: Animation) {
  motion.pause()
  let last = performance.now()
  const frame = (now: number) => {
    if (motion.playState !== 'paused') return
    const time = Number(motion.currentTime) + Math.min(now - last, 34)
    last = now
    const end = motion.effect?.getComputedTiming().endTime
    if (typeof end !== 'number' || time >= end) return motion.finish()
    motion.currentTime = time
    requestAnimationFrame(frame)
  }
  requestAnimationFrame(frame)
}

// the keyboard drops as the sheet leaves, as UIKit ends editing with it
function endEditing(dialog: HTMLElement, popup: HTMLElement) {
  const active = document.activeElement
  if (active !== popup && dialog.contains(active) && editable(active))
    popup.focus({ preventScroll: true })
}

function offsetY(element: HTMLElement) {
  const { transform } = getComputedStyle(element)
  return transform === 'none' ? 0 : new DOMMatrixReadOnly(transform).m42
}

const VIEWPORT_STYLE: CSSProperties = {
  position: 'fixed',
  inset: 0,
  width: '100%',
  height: '100%',
  maxWidth: 'none',
  maxHeight: 'none',
  margin: 0,
  padding: 0,
  border: 0,
  background: 'transparent',
  color: 'inherit',
  overflow: 'hidden',
  outline: 'none',
}

// the `dialog` element. renders nothing while closed and not exiting.
export function Viewport({
  keepMounted = false,
  nativeSheet: _nativeSheet,
  ...props
}: PartProps<DialogState> & {
  keepMounted?: boolean
  nativeSheet?: Pick<
    SheetProps,
    'presentationDragIndicator' | 'presentationContentInteraction'
  >
}) {
  const context = useDialogContext('Viewport')
  if (!context.mounted && !keepMounted) return null
  return (
    <>
      <style href="one-ui-dialog" precedence="one-ui">
        {DIALOG_CSS}
      </style>
      {renderPart(
        'dialog',
        state(context),
        {
          ref: context.setViewport,
          'aria-labelledby': context.titleId,
          'aria-describedby': context.descriptionId,
          'aria-modal': context.modal || undefined,
          'data-one-ui-dialog': '',
          style: {
            ...VIEWPORT_STYLE,
            ...sheetInsetStyle(context.inset),
            pointerEvents: !context.open || !context.modal ? 'none' : undefined,
          },
          ...attributes(context),
          ...nestingAttributes(context),
        },
        props,
        'dialog.viewport',
      )}
    </>
  )
}

const pressesClosingPopup = new WeakSet<EventTarget>()
const pressesInsidePanel = new WeakSet<EventTarget>()

// a press outside the panel asks to close, unless it only closed a popup that was
// open inside the dialog. where it began decides, as in Base UI: a panel that moves
// under a press, as a sheet settling does, turns its click into one on the dim.
// `panel` finds the panel in a pressed element that holds it
function outsidePress(
  context: DialogContextValue,
  panel?: (pressed: Element) => Element | null,
) {
  return {
    onPointerDown: (event: PointerEvent<HTMLElement>) => {
      const { currentTarget, target } = event
      if (context.popupOpenInside()) pressesClosingPopup.add(currentTarget)
      else pressesClosingPopup.delete(currentTarget)
      if (target instanceof Node && panel?.(currentTarget)?.contains(target))
        pressesInsidePanel.add(currentTarget)
      else pressesInsidePanel.delete(currentTarget)
    },
    onClick: (event: MouseEvent<HTMLElement>) => {
      const began = pressesInsidePanel.delete(event.currentTarget)
      if (!context.open || pressesClosingPopup.delete(event.currentTarget) || began)
        return
      const { target } = event
      if (target instanceof Node && panel?.(event.currentTarget)?.contains(target)) return
      context.requestClose('outside-press', event.nativeEvent)
    },
  }
}

// a nested dialog's backdrop is drawn only with `forceRender`, as in Base UI, so
// the page dims once; undrawn, it still takes the outside press
export function Backdrop({
  forceRender = false,
  onClick,
  onPointerDown,
  ...props
}: PartProps<DialogState> & { forceRender?: boolean }) {
  const context = useDialogContext('Backdrop')
  const handlers = { onClick, onPointerDown }
  return renderPart(
    'div',
    state(context),
    {
      ref: context.backdropRef,
      role: 'presentation',
      style: { position: 'fixed', inset: 0 },
      ...outsidePress(context),
      ...attributes(context),
    },
    context.nested && !forceRender ? handlers : { ...props, ...handlers },
    'dialog.backdrop',
  )
}

const CARD_SCROLLER: CSSProperties = {
  position: 'fixed',
  top: 'var(--one-visual-top, 0px)',
  right: 0,
  bottom: 'var(--one-keyboard-inset, 0px)',
  left: 0,
  display: 'flex',
  alignItems: 'center',
  justifyContent: 'center',
  overflow: 'hidden',
  pointerEvents: 'none',
}

// a cover fills the visible viewport above any keyboard
const COVER_SCROLLER: CSSProperties = { ...CARD_SCROLLER, alignItems: 'stretch' }

// the scroller runs the bleed's depth past the bottom edge, so whatever lies
// below the panel there (its bleed, or the gap under an inset one) can come into
// view when a keyboard lifts the sheet
const SHEET_SCROLLER: CSSProperties = {
  position: 'fixed',
  left: 0,
  right: 0,
  bottom: `calc(-1 * ${SHEET_BLEED})`,
  boxSizing: 'border-box',
  paddingLeft: 'var(--one-sheet-inset-left, 0px)',
  paddingRight: 'var(--one-sheet-inset-right, 0px)',
  overflowX: 'hidden',
  overflowY: 'auto',
  overscrollBehavior: 'contain',
  scrollSnapType: 'y mandatory',
  scrollbarWidth: 'none',
  willChange: 'transform',
}

function length(point: number) {
  return point <= 1 ? `${point * 100}dvh` : `${point}px`
}

// the visible card or sheet panel. in a sheet the scroll offset is the visible
// height: the closed point sits at 0, each lower detent at its height, and the
// panel's own start at the top detent. below the panel lies its bleed when it is
// attached, or else its gap from the bottom edge, and then whatever a keyboard
// still covers of a sheet that can rise no further.
export function Popup({
  scrollbarWidth,
  ...props
}: PartProps<DialogState> & {
  scrollbarWidth?: CSSProperties['scrollbarWidth']
}) {
  const context = useDialogContext('Popup')
  const { setScroller } = context
  const sheet = context.presentation === 'sheet'
  const points = context.snapPoints ?? []
  const top = points.length ? Math.max(...points) : undefined
  const nestedDialogs: CSSProperties & Partial<Record<'--nested-dialogs', number>> = {
    '--nested-dialogs': context.nestedOpenDialogs,
  }
  return (
    <>
      {sheet ? <div data-one-sheet-edge="" aria-hidden /> : null}
      <div
        ref={setScroller}
        data-one-sheet-scroller={sheet ? '' : undefined}
        // the scroller takes the touches that drag the sheet, so it also takes
        // the presses on the dim around the panel
        {...(sheet
          ? outsidePress(context, (scroller) =>
              scroller.querySelector(':scope > [data-one-sheet-popup]'),
            )
          : undefined)}
        onScroll={
          sheet && context.defaultSnapPoint !== undefined
            ? ({ currentTarget }) => {
                const height = Math.min(
                  sheetReach(currentTarget),
                  currentTarget.scrollTop,
                )
                currentTarget.style.setProperty(
                  '--one-sheet-visible-height',
                  `${height}px`,
                )
              }
            : undefined
        }
        style={
          sheet
            ? {
                ...SHEET_SCROLLER,
                scrollbarWidth: scrollbarWidth ?? SHEET_SCROLLER.scrollbarWidth,
                height: `calc(min(${top ? length(top) : '100dvh'}, 100dvh - var(--one-sheet-inset-top, 0px)) + ${SHEET_BLEED})`,
              }
            : context.presentation === 'cover'
              ? COVER_SCROLLER
              : CARD_SCROLLER
        }
      >
        <div
          style={
            sheet
              ? {
                  height: `calc(100% - ${SHEET_BLEED})`,
                  scrollSnapAlign: 'start',
                  // a drag on the dim does not move the sheet
                  touchAction: 'none',
                }
              : { display: 'none' }
          }
        />
        {sheet
          ? points
              .filter((point) => point !== top)
              .map((point) => (
                <div
                  key={point}
                  data-snap-point={point}
                  style={{
                    position: 'absolute',
                    top: length(point),
                    width: '100%',
                    height: 0,
                    scrollSnapAlign: 'start',
                    scrollSnapStop: 'always',
                  }}
                />
              ))
          : null}
        {renderPart(
          'div',
          state(context),
          {
            ref: context.setPopup,
            tabIndex: -1,
            'data-one-sheet-popup': sheet ? '' : undefined,
            style: {
              ...nestedDialogs,
              ...(sheet
                ? {
                    boxSizing: 'border-box',
                    marginInline: 'auto',
                    pointerEvents: 'auto',
                    scrollSnapAlign: 'start',
                    scrollSnapStop: 'always',
                    // the snap area runs over everything below the panel (its
                    // bleed is its own border) to the scroller's end, so a panel
                    // taller than its room rests anywhere along itself. WebKit
                    // sizes that room by the whole scroller, ignoring
                    // scroll-padding, and never rests inside an area a negative
                    // scroll-margin trims
                    scrollMarginBottom:
                      'calc(var(--one-sheet-below, 0px) + var(--one-sheet-occluded, 0px))',
                    minHeight: top
                      ? 'calc(100% - var(--one-sheet-below, 0px))'
                      : undefined,
                  }
                : context.presentation === 'cover'
                  ? { pointerEvents: 'auto', flex: 1, boxSizing: 'border-box' }
                  : { pointerEvents: 'auto' }),
            },
            ...attributes(context),
            ...nestingAttributes(context),
          },
          props,
          'dialog.popup',
        )}
        {sheet ? (
          <div
            aria-hidden
            style={{
              height:
                'calc(var(--one-sheet-below, 0px) + var(--one-sheet-occluded, 0px))',
              touchAction: 'none',
            }}
          />
        ) : null}
      </div>
    </>
  )
}

export function Title(props: PartProps<DialogState>) {
  const context = useDialogContext('Title')
  const id = useId()
  const { setTitleId } = context
  useLayoutEffect(() => {
    setTitleId(id)
    return () => setTitleId(undefined)
  }, [id, setTitleId])
  return renderPart('h2', state(context), { id }, props, 'dialog.title')
}

export function Description(props: PartProps<DialogState>) {
  const context = useDialogContext('Description')
  const id = useId()
  const { setDescriptionId } = context
  useLayoutEffect(() => {
    setDescriptionId(id)
    return () => setDescriptionId(undefined)
  }, [id, setDescriptionId])
  return renderPart('p', state(context), { id }, props, 'dialog.description')
}

export function Close(props: PartProps<DialogState>) {
  const context = useDialogContext('Close')
  return renderPart(
    'button',
    state(context),
    {
      type: 'button',
      onClick: (event) => {
        context.requestClose('close-press', event.nativeEvent)
      },
    },
    props,
    'dialog.close',
  )
}
