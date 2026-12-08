// how much of the layout viewport an on-screen keyboard covers. Safari's
// keyboard covers the bottom of the layout viewport without resizing it, and
// focusing a field pans the visual viewport within it, so a fixed overlay
// pinned to the bottom sits under the keyboard. the layout height comes from
// clientHeight, which holds still while innerHeight shrinks and wobbles with
// the keyboard on iOS. a browser that resizes the layout viewport for the
// keyboard (Chrome Android, `interactive-widget=resizes-content`) leaves no
// overlap, so nothing is lifted twice. a pinch zoom is the person looking
// closer, not a keyboard, so it reports nothing.

export type KeyboardOverlap = {
  // the covered bottom of the layout viewport, in CSS pixels
  inset: number
  // where the visible part starts, after Safari's focus pan
  top: number
}

const OPEN_THRESHOLD = 60

export function editable(element: EventTarget | null): element is HTMLElement {
  if (element instanceof HTMLTextAreaElement)
    return !element.readOnly && !element.disabled
  if (element instanceof HTMLInputElement)
    return (
      !element.readOnly &&
      !element.disabled &&
      ![
        'button',
        'checkbox',
        'radio',
        'range',
        'color',
        'file',
        'submit',
        'reset',
        'image',
      ].includes(element.type)
    )
  return element instanceof HTMLElement && element.isContentEditable
}

// the focused element, through any shadow roots
function focused() {
  let active = document.activeElement
  while (active?.shadowRoot?.activeElement) active = active.shadowRoot.activeElement
  return active
}

export function trackKeyboardOverlap(
  change: (overlap: KeyboardOverlap) => void,
): () => void {
  const viewport = window.visualViewport
  if (!viewport) return () => {}
  let frame = 0
  let last = { inset: -1, top: -1 }
  const measure = () => {
    frame = 0
    const layout = document.documentElement.clientHeight
    const zoomed = Math.abs(viewport.scale - 1) > 0.01
    const shrunk = layout - viewport.height
    // WebKit resizes the viewport only once a closing keyboard has gone, a quarter
    // second after it starts down. focus leaving every field is what closes it, so
    // a frame after that (moving between two fields blurs one and focuses the next
    // at once) the keyboard counts as gone and whatever it lifted drops with it
    const open = !zoomed && shrunk > OPEN_THRESHOLD && editable(focused())
    const top = open ? Math.max(0, viewport.offsetTop) : 0
    const inset = open ? Math.max(0, layout - (viewport.offsetTop + viewport.height)) : 0
    if (inset === last.inset && top === last.top) return
    last = { inset, top }
    change(last)
  }
  const schedule = () => {
    if (!frame) frame = requestAnimationFrame(measure)
  }
  // the screen stalls for a few frames as a keyboard starts down, so what it
  // lifted is let go a frame later, once the keyboard is moving too
  const released = () => requestAnimationFrame(schedule)
  measure()
  viewport.addEventListener('resize', schedule)
  viewport.addEventListener('scroll', schedule)
  // Chrome keeps resizing the layout viewport after the visual viewport settles
  window.addEventListener('resize', schedule)
  document.addEventListener('focusin', schedule)
  document.addEventListener('focusout', released)
  return () => {
    cancelAnimationFrame(frame)
    viewport.removeEventListener('resize', schedule)
    viewport.removeEventListener('scroll', schedule)
    window.removeEventListener('resize', schedule)
    document.removeEventListener('focusin', schedule)
    document.removeEventListener('focusout', released)
  }
}

const TAP_SLOP = 10

// focuses a field without WebKit's reveal: preventScroll alone still lets iOS pan
// the page toward a field in a transformed or fixed overlay, so for the one
// synchronous focus call the field reads as far above the screen and invisible,
// and the pan has nowhere to go. iOS shows the keyboard only for a focus made
// inside the touch gesture, so this runs in touchend
function focusWithoutReveal(field: HTMLElement) {
  const { opacity, transform, transition } = field.style
  field.style.transition = 'none'
  field.style.opacity = '0'
  field.style.transform = 'translateY(-2000px)'
  field.focus({ preventScroll: true })
  field.style.opacity = opacity
  field.style.transform = transform
  field.style.transition = transition
}

// while a modal overlay is open, typing into it never moves the page behind it:
// a tap on a field focuses it without the reveal pan, any scroll WebKit still
// makes goes back at once, and when the keyboard's Done drops focus to the page
// it returns to the overlay. the overlay keeps the field in view itself
export function holdForKeyboard(
  root: HTMLElement,
  home: () => HTMLElement | null,
): () => void {
  const viewport = window.visualViewport
  if (!viewport) return () => {}
  // the page's offset once the overlay has locked it, a frame after mounting
  let held: { x: number; y: number } | null = null
  const hold = requestAnimationFrame(() => {
    held = { x: window.scrollX, y: window.scrollY }
  })
  let tap: { field: HTMLElement; x: number; y: number } | null = null
  const start = (event: TouchEvent) => {
    const touch = event.touches[0]
    tap =
      event.touches.length === 1 &&
      editable(event.target) &&
      event.target !== document.activeElement
        ? { field: event.target, x: touch.clientX, y: touch.clientY }
        : null
  }
  const move = (event: TouchEvent) => {
    const touch = event.touches[0]
    if (tap && Math.hypot(touch.clientX - tap.x, touch.clientY - tap.y) > TAP_SLOP)
      tap = null
  }
  const cancel = () => {
    tap = null
  }
  const end = (event: TouchEvent) => {
    const field = tap?.field
    tap = null
    const touch = event.changedTouches[0]
    // a pinch-zoomed page is the person's to move
    if (!field || !touch || Math.abs(viewport.scale - 1) > 0.01) return
    event.preventDefault()
    focusWithoutReveal(field)
    // the prevented touchend sends no click, so the field still gets one
    field.dispatchEvent(
      new MouseEvent('click', {
        bubbles: true,
        cancelable: true,
        clientX: touch.clientX,
        clientY: touch.clientY,
        detail: 1,
        view: window,
      }),
    )
  }
  const scrolled = () => {
    if (held && (window.scrollX !== held.x || window.scrollY !== held.y))
      window.scrollTo({ left: held.x, top: held.y, behavior: 'instant' })
  }
  const left = (event: FocusEvent) => {
    if (event.relatedTarget || !editable(event.target)) return
    requestAnimationFrame(() => {
      if (root.isConnected && document.activeElement === document.body)
        home()?.focus({ preventScroll: true })
    })
  }
  root.addEventListener('touchstart', start, { passive: true })
  root.addEventListener('touchmove', move, { passive: true })
  root.addEventListener('touchend', end)
  root.addEventListener('touchcancel', cancel, { passive: true })
  root.addEventListener('focusout', left)
  window.addEventListener('scroll', scrolled)
  return () => {
    cancelAnimationFrame(hold)
    root.removeEventListener('touchstart', start)
    root.removeEventListener('touchmove', move)
    root.removeEventListener('touchend', end)
    root.removeEventListener('touchcancel', cancel)
    root.removeEventListener('focusout', left)
    window.removeEventListener('scroll', scrolled)
  }
}
