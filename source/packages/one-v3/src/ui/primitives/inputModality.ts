// the last input's modality. a press records whether it was a touch, for what
// opens differently by touch: a dialog opened by touch raises no keyboard unless
// a field in it asks for focus. on the web the focused element carries
// data-focus-visible by chromium's modality rules, which the skin's focus-visible
// state reads, since safari matches :focus-visible on any script focus after a tap.
// the native core decides :focus-visible by the same rules itself

let touch = false
// script focus before any press shows the ring, as in chromium
let keyboard = true

const web = process.env.VITE_NATIVE !== '1'
const VISIBLE = 'data-focus-visible'
const UNTYPED_INPUTS = new Set([
  'checkbox',
  'radio',
  'button',
  'submit',
  'reset',
  'image',
  'file',
  'color',
  'range',
  'hidden',
])

// an element taking typed input shows focus whatever the modality
function takesTypedInput(element: Element) {
  if (element instanceof HTMLTextAreaElement) return true
  if (element instanceof HTMLInputElement) return !UNTYPED_INPUTS.has(element.type)
  return element instanceof HTMLElement && element.isContentEditable
}

function focusedElement() {
  const active = document.activeElement
  return active && active !== document.body ? active : null
}

let tracking = false

// installs the document listeners once; whatever reads the modality calls it at load
export function trackInputModality() {
  if (tracking || typeof document === 'undefined') return
  tracking = true
  const options = { capture: true, passive: true }
  document.addEventListener(
    'pointerdown',
    (event) => {
      touch = event.pointerType === 'touch'
      keyboard = false
      const active = web && focusedElement()
      if (active && !takesTypedInput(active)) active.removeAttribute(VISIBLE)
    },
    options,
  )
  document.addEventListener(
    'keydown',
    (event) => {
      touch = false
      // a shortcut chord is not keyboard navigation
      if (event.metaKey || event.ctrlKey || event.altKey) return
      keyboard = true
      if (web) focusedElement()?.setAttribute(VISIBLE, '')
    },
    options,
  )
  if (web) {
    document.addEventListener(
      'focusin',
      ({ target }) => {
        if (target instanceof Element && (keyboard || takesTypedInput(target)))
          target.setAttribute(VISIBLE, '')
      },
      options,
    )
    document.addEventListener(
      'focusout',
      ({ target }) => {
        if (target instanceof Element) target.removeAttribute(VISIBLE)
      },
      options,
    )
  }
}

export function pressedByTouch() {
  return touch
}

// whether focus on `element` shows, by the rules above rather than safari's
export function focusVisible(element: Element) {
  return web ? element.hasAttribute(VISIBLE) : element.matches(':focus-visible')
}
