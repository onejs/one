type FocusContainer = Pick<Document, 'querySelectorAll'>

const TABBABLE =
  'a[href], button:not([disabled]), input:not([disabled]), select:not([disabled]), textarea:not([disabled]), summary, [contenteditable]:not([contenteditable="false"]), [tabindex]'

// Node.DOCUMENT_POSITION_PRECEDING and _FOLLOWING, which the ios core does not define
const PRECEDING = 2
const FOLLOWING = 4

const stops = (element: HTMLElement) =>
  element.tabIndex >= 0 && !element.closest('[inert]') && element.checkVisibility()

// the stops Tab visits inside `container`, in tab order: positive tabIndex first
export function tabbables(container: FocusContainer = document): HTMLElement[] {
  const found = Array.from(container.querySelectorAll<HTMLElement>(TABBABLE)).filter(
    stops,
  )
  return [
    ...found
      .filter((element) => element.tabIndex > 0)
      .sort((a, b) => a.tabIndex - b.tabIndex),
    ...found.filter((element) => element.tabIndex === 0),
  ]
}

export type FocusDirection = 'next' | 'previous' | 'first' | 'last'

// moves focus to a stop in `list` from the focused element, which need not be
// one of them (a roving item off the tab order, or the container itself)
export function focusAmong(
  list: readonly HTMLElement[],
  direction: FocusDirection,
  loop: boolean,
): HTMLElement | null {
  const active = document.activeElement
  const at = active instanceof HTMLElement ? list.indexOf(active) : -1
  const forward = direction === 'next' || direction === 'first'
  let target =
    direction === 'first'
      ? list[0]
      : direction === 'last'
        ? list.at(-1)
        : at >= 0
          ? list[at + (forward ? 1 : -1)]
          : active && active !== document.body
            ? forward
              ? list.find(
                  (element) => active.compareDocumentPosition(element) & FOLLOWING,
                )
              : list.findLast(
                  (element) => active.compareDocumentPosition(element) & PRECEDING,
                )
            : forward
              ? list[0]
              : list.at(-1)
  if (!target && loop) target = forward ? list[0] : list.at(-1)
  target?.focus()
  return target ?? null
}

export const focusUsable = (element: HTMLElement) =>
  !element.closest('[inert]') &&
  !element.matches(':disabled') &&
  element.checkVisibility()

// the browser's own pick can land on a scrollable container ahead of the
// first control, so focus goes to a visible control asking for it, else the
// first one Tab reaches
export function focusTarget(container: FocusContainer) {
  const found = tabbables(container)
  return (
    Array.from(container.querySelectorAll<HTMLElement>('[autofocus]')).find(
      (element) =>
        found.includes(element) || (element.tabIndex < 0 && focusUsable(element)),
    ) ?? found[0]
  )
}

// whether focus has nowhere better to be than where a closing layer sends it:
// still inside `container`, or dropped to the page or a dialog by the close
export function focusLeftBehind(container: HTMLElement) {
  const active = document.activeElement
  return (
    !active ||
    active === document.body ||
    active instanceof HTMLDialogElement ||
    container.contains(active)
  )
}

// the control after (or before) `anchor` in tab order, passing over everything
// inside `popup`: where Tab from a popup goes once the popup closes
export function tabbableBeside(
  anchor: HTMLElement | null,
  popup: HTMLElement,
  backwards: boolean,
): HTMLElement | null {
  const tabbable = Array.from(document.querySelectorAll<HTMLElement>(TABBABLE)).filter(
    (element) => element === anchor || (!popup.contains(element) && stops(element)),
  )
  const at = anchor ? tabbable.indexOf(anchor) : -1
  return tabbable[at + (backwards ? -1 : 1)] ?? anchor
}
