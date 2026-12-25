import { createElement, useLayoutEffect } from 'react'
import { createPortal } from 'react-dom'
import { createRoot } from 'react-dom/client'
import { createOneDOMRoot } from '../../src/react-runtime/browser'
import { flushDOMRoots } from '../../src/react-runtime/flushRoots'

const renderers = { 'React DOM': createRoot, One: createOneDOMRoot }
export type Renderer = keyof typeof renderers
export type Place = 'the page' | 'a shadow root' | 'a closed shadow root' | 'a portal'
export type Control = 'button' | 'input' | 'textarea' | 'p'
type Effect = () => void | (() => void)

class Field extends HTMLElement {
  readonly field = this.attachShadow({ mode: 'open' }).appendChild(
    document.createElement('input'),
  )
  whenPlaced = () => {}
  connectedCallback() {
    this.whenPlaced()
  }
}
customElements.define('x-field', Field)

function List({
  rows,
  effect,
  hear,
  press,
}: {
  readonly rows: readonly string[]
  readonly effect: Effect | undefined
  readonly hear: (event: 'focus' | 'blur') => void
  readonly press: (row: string) => void
}) {
  useLayoutEffect(() => effect?.(), [effect, rows])
  return (
    <ul onFocus={() => hear('focus')} onBlur={() => hear('blur')}>
      {rows.map((row) => (
        <li key={row}>
          {/* webkit focuses a clicked button only by its tabIndex */}
          <button type="button" id={row} tabIndex={0} onClick={() => press(row)}>
            {row}
          </button>
          <input defaultValue="a line of text" />
          <textarea defaultValue="a line of text" />
          <p contentEditable suppressContentEditableWarning>
            a line of text
          </p>
          {createElement('x-field')}
        </li>
      ))}
    </ul>
  )
}

function Board({ names }: { readonly names: readonly string[] }) {
  return names.map((column) => (
    <section key={column}>
      {names.map((card) => (
        <p key={card} contentEditable suppressContentEditableWarning>
          a line of text
        </p>
      ))}
    </section>
  ))
}

function movedUp(rows: readonly string[], row: string) {
  const at = rows.indexOf(row)
  return at < 1 ? rows : [...rows.slice(0, at - 1), row, rows[at - 1]!, ...rows.slice(at + 1)]
}

function open(renderer: Renderer, place: Place = 'the page') {
  const section = document.body.appendChild(document.createElement('section'))
  const tree = place.endsWith('shadow root')
    ? section.attachShadow({ mode: place === 'a shadow root' ? 'open' : 'closed' })
    : document
  const container = document.createElement('div')
  ;(tree === document ? section : tree).append(container)
  const root = renderers[renderer](container)
  const heard: string[] = []
  const show = (rows: readonly string[], effect?: Effect) => {
    const list = (
      <List
        rows={rows}
        effect={effect}
        hear={(event) => heard.push(event)}
        press={(row) => show(movedUp(rows, row))}
      />
    )
    flushDOMRoots(() =>
      root.render(place === 'a portal' ? createPortal(list, section) : list),
    )
  }
  const control = <K extends Control>(row: number, kind: K) =>
    (tree === document ? section : tree).querySelectorAll(kind)[row]!
  return { heard, tree, container, show, control, close: () => root.unmount() }
}

function select(control: HTMLElement) {
  if (control instanceof HTMLInputElement || control instanceof HTMLTextAreaElement)
    control.setSelectionRange(2, 6, 'backward')
  else if (control.firstChild && control.isContentEditable)
    getSelection()!.setBaseAndExtent(control.firstChild, 6, control.firstChild, 2)
}

function selected(control: HTMLElement) {
  if (control instanceof HTMLInputElement || control instanceof HTMLTextAreaElement)
    return [control.selectionStart, control.selectionEnd, control.selectionDirection]
  const { anchorNode, anchorOffset, focusOffset } = getSelection()!
  return control.isContentEditable && control.contains(anchorNode)
    ? [anchorOffset, focusOffset]
    : null
}

const rows = ['first', 'second', 'third']
// both renderers move the first row to turn them so
const turned = ['second', 'third', 'first', 'fourth']

const scenes = {
  open,

  move(renderer: Renderer, place: Place, kind: Control) {
    const { heard, tree, show, control } = open(renderer, place)
    show(rows)
    document.body.style.height = '400vh'
    const moved = control(0, kind)
    moved.focus()
    select(moved)
    scrollTo(0, 2000)
    const scrolledTo = scrollY
    heard.length = 0
    show(turned)
    return {
      focused: tree.activeElement === moved,
      selected: selected(moved),
      scrolled: scrollY - scrolledTo,
      heard,
    }
  },

  moveInAMovedParent(renderer: Renderer) {
    const root = renderers[renderer](
      document.body.appendChild(document.createElement('div')),
    )
    const show = (names: readonly string[]) =>
      flushDOMRoots(() => root.render(<Board names={names} />))
    show(rows)
    const moved = document.querySelector('p')!
    moved.focus()
    select(moved)
    show(turned)
    return { focused: document.activeElement === moved, selected: selected(moved) }
  },

  selectionReads(kind: Control, row: number) {
    const { show, control } = open('One')
    show(rows)
    const focused = control(row, kind)
    focused.focus()
    const { getSelection } = window
    let reads = 0
    window.getSelection = () => {
      reads++
      return getSelection.call(window)
    }
    show(turned)
    window.getSelection = getSelection
    return { focused: document.activeElement === focused, reads }
  },

  moveComponent(takesFocus: boolean) {
    const { heard, show, control } = open('One')
    show(rows)
    const component = document.querySelector('x-field')
    if (!(component instanceof Field)) throw new Error('the list holds no x-field')
    const { field } = component
    if (takesFocus) {
      control(0, 'button').focus()
      component.whenPlaced = () => field.focus()
    } else field.focus()
    heard.length = 0
    show(turned)
    return { focused: component.shadowRoot!.activeElement === field, heard }
  },

  remove(renderer: Renderer, place: Place) {
    const { heard, tree, show, control } = open(renderer, place)
    show(rows)
    control(1, 'button').focus()
    heard.length = 0
    show(['first', 'third'], () => control(1, 'button').focus())
    return { focused: tree.activeElement?.id, heard }
  },

  unmount(renderer: Renderer) {
    const { heard, show, control, close } = open(renderer)
    show(rows)
    control(1, 'button').focus()
    heard.length = 0
    close()
    return heard
  },

  effects(renderer: Renderer) {
    const { heard, show, control } = open(renderer)
    const inner = open(renderer)
    inner.show(rows)
    show(rows, () => () => {
      inner.show(turned)
      control(2, 'button').focus()
    })
    control(0, 'button').focus()
    heard.length = 0
    show([...rows])
    const inCleanup = heard.splice(0)
    control(0, 'button').focus()
    heard.length = 0
    show([...rows], () => {
      inner.show(rows)
      control(2, 'button').focus()
    })
    return { inCleanup, inEffect: heard }
  },

  async focusInARootACleanupFlushes(renderer: Renderer) {
    const { heard, show, control } = open(renderer)
    const inner = open(renderer)
    show(rows, () => () => inner.show(rows, () => inner.control(0, 'button').focus()))
    control(0, 'button').focus()
    heard.length = 0
    show([...rows])
    // react-dom flushes it once the commit has ended
    await new Promise((resolve) => setTimeout(resolve))
    return { outer: heard, inner: inner.heard }
  },

  afterBrokenCommit(renderer: Renderer) {
    const { heard, container, show, control } = open(renderer)
    show(rows)
    container.querySelector('li')!.remove()
    let broke = false
    try {
      show(['second', 'third'])
    } catch {
      broke = true
    }
    control(1, 'button').focus()
    return { broke, heard }
  },
}

declare global {
  var scenes: Scenes
}
export type Scenes = typeof scenes
globalThis.scenes = scenes
