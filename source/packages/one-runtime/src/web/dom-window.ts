// the web globals a native app reads, installed by the native roots
// (plans/one/one-v3/html-api-series-a.md series A). as in a browser, `window` is the
// global object; `document` is an EventTarget without createElement, so
// `canUseDOM` style checks still see no DOM.

import { installDOMFormData } from '../core/web/dom-form'
import { DOMRectList, ElementGeometry } from '../core/web/dom-geometry'
import {
  IntersectionObserver,
  IntersectionObserverEntry,
} from '../core/web/dom-intersection'
import { DOMList } from '../core/web/dom-list'
import {
  mediaMatcher,
  MediaQueryList,
  MediaQueryListEvent,
  collectMediaChanges,
} from '../core/web/dom-media'
import { MutationObserver, MutationRecord } from '../core/web/dom-mutations'
import { ResizeObserver, ResizeObserverEntry } from '../core/web/dom-observers'
import { PeachRange } from '../core/web/dom-selection'
import { installDOMStorage } from '../core/web/dom-storage'
import { AppState, type PeachCore } from './coreContract'
import { EventTarget } from './dom-event-target'
import { dispatchOuter, Event, installEventGlobals, setOuterTargets } from './dom-events'
import { installFileList } from './dom-file'
import { DOMMatrixReadOnly } from './dom-matrix'
import { DOMRect, DOMRectReadOnly } from './dom-rect'
import {
  createViewTransitions,
  type PeachDocument,
  type ViewTransitionUpdate,
} from './dom-view-transition'
import type { PeachInstance } from './react-client'

type Viewport = Required<
  Pick<PeachCore, 'styleViewport' | 'observeStyleViewport' | 'mediaMatch'>
> &
  Pick<PeachCore, 'localStorage'>

let visibility: 'visible' | 'hidden' = 'visible'
let documentViewport: (() => { width: number; height: number }) | undefined
let documentFocus: (() => PeachInstance | null) | undefined
type Root = {
  document: PeachDocument
  hit(x: number, y: number): PeachInstance | undefined
  elementById(id: string): PeachInstance | undefined
  focused(): PeachInstance | undefined
  element(): ElementGeometry
  body(): ElementGeometry
  select(selector: string): PeachInstance[]
  selection(): import('../core/web/dom-selection').PeachSelection
}
const roots: Root[] = []
const unmountedDocument = createViewTransitions(
  () => 0,
  (update) => update(),
)

export function documentRoot(root: Root) {
  roots.unshift(root)
  return () => {
    const index = roots.indexOf(root)
    if (index >= 0) roots.splice(index, 1)
  }
}

export class DOMDocument extends EventTarget {
  readonly nodeType = 9
  readonly nodeName = '#document'
  readonly parentNode = null
  get defaultView() {
    return globalThis
  }
  get visibilityState() {
    return visibility
  }
  get hidden() {
    return visibility === 'hidden'
  }
  get activeElement() {
    if (documentFocus) return documentFocus()
    for (const root of roots) {
      const focused = root.focused()
      if (focused) return focused
    }
    return null
  }
  get documentElement() {
    return roots[0]?.element() ?? null
  }
  get body() {
    return roots[0]?.body() ?? null
  }
  get scrollingElement() {
    return this.documentElement
  }
  createRange() {
    return new PeachRange()
  }
  startViewTransition(update?: ViewTransitionUpdate) {
    return (roots[0]?.document ?? unmountedDocument).startViewTransition(update)
  }
  getSelection() {
    return (
      this.activeElement?.ownerDocument?.getSelection() ?? roots[0]?.selection() ?? null
    )
  }
  contains(other: { readonly isConnected?: boolean } | null) {
    return other === this || !!other?.isConnected
  }
  querySelector(selector: string) {
    return roots[0]?.select(selector)[0] ?? null
  }
  querySelectorAll(selector: string) {
    return new DOMList(roots[0]?.select(selector) ?? [])
  }
  // a point over no element finds none; a browser finds its html element
  elementFromPoint(x: number, y: number) {
    const size = documentViewport?.()
    if (!size || !(x >= 0 && y >= 0 && x <= size.width && y <= size.height)) return null
    for (const root of roots) {
      const found = root.hit(x, y)
      if (found) return found
    }
    return null
  }
  getElementById(id: string) {
    if (!id) return null
    for (const root of roots) {
      const element = root.elementById(id)
      if (element) return element
    }
    return null
  }
}

export const document = new DOMDocument()

// a live read of the core's computed values: getPropertyValue takes a css
// name, and a property access its camel case or dashed name
export function getComputedStyle(element: ElementGeometry) {
  const read = (property: string) =>
    element.container.core.computedValue?.(element.styleNode(property), property) ?? ''
  const declaration = { getPropertyValue: read, getPropertyPriority: () => '' }
  return new Proxy(declaration, {
    get(target, key, receiver) {
      if (typeof key !== 'string' || key in target)
        return Reflect.get(target, key, receiver)
      return read(
        key.includes('-') ? key : key.replace(/[A-Z]/g, (c) => '-' + c.toLowerCase()),
      )
    },
  })
}

// an inactive app, under the app switcher or a system alert, stays visible
export function documentAppState(state: AppState) {
  const next = state === AppState.background ? 'hidden' : 'visible'
  if (next === visibility) return
  visibility = next
  const event = new Event('visibilitychange', { bubbles: true })
  event.isTrusted = true
  dispatchOuter(event, document)
}

let formDataInstalled = false
let stopViewport: (() => void) | undefined
let windowCore: Viewport | undefined

// the interfaces an app tests elements with. every native element is one class,
// so each interface matches by tag, and constructing one throws as in browsers
function domInterface(name: string, matches: (value: unknown) => boolean) {
  const Interface = function () {
    throw new TypeError('Illegal constructor')
  }
  Object.defineProperties(Interface, {
    name: { value: name },
    [Symbol.hasInstance]: { value: matches },
  })
  return Interface
}
const tagOf = (value: unknown) => (value instanceof ElementGeometry ? value.tagName : '')
const tagInterface = (name: string, tag: string) =>
  domInterface(name, (value) => tagOf(value) === tag)
const isElement = (value: unknown) => {
  const tag = tagOf(value)
  return tag !== '' && tag !== '#TEXT'
}
const isSVGElement = (value: unknown) => /[a-z]/.test(tagOf(value))
const elementInterfaces = {
  Node: domInterface(
    'Node',
    (value) => value instanceof DOMDocument || tagOf(value) !== '',
  ),
  Element: domInterface('Element', isElement),
  HTMLElement: domInterface(
    'HTMLElement',
    (value) => isElement(value) && !isSVGElement(value),
  ),
  HTMLButtonElement: tagInterface('HTMLButtonElement', 'BUTTON'),
  HTMLCanvasElement: tagInterface('HTMLCanvasElement', 'CANVAS'),
  HTMLDialogElement: tagInterface('HTMLDialogElement', 'DIALOG'),
  HTMLInputElement: tagInterface('HTMLInputElement', 'INPUT'),
  HTMLTextAreaElement: tagInterface('HTMLTextAreaElement', 'TEXTAREA'),
  NodeList: domInterface('NodeList', (value) => value instanceof DOMList),
  SVGElement: domInterface('SVGElement', isSVGElement),
}

type WindowDocument = { getSelection(): unknown }

// the members a window answers from its own viewport: the global window's, and each
// secondary desktop window's view of it
function defineWindow(
  ownWindow: object,
  core: Viewport,
  ownDocument: WindowDocument,
  scrolling: () => ElementGeometry | null,
) {
  const viewport = () => core.styleViewport()
  const scrollX = { get: () => scrolling()?.scrollLeft ?? 0, configurable: true }
  const scrollY = { get: () => scrolling()?.scrollTop ?? 0, configurable: true }
  Object.defineProperties(ownWindow, {
    self: { value: ownWindow, configurable: true, writable: true },
    parent: { value: ownWindow, configurable: true, writable: true },
    document: { value: ownDocument, configurable: true, writable: true },
    screen: {
      configurable: true,
      value: {
        get width() {
          return viewport().width
        },
        get height() {
          return viewport().height
        },
      },
    },
    innerWidth: { get: () => viewport().width, configurable: true },
    innerHeight: { get: () => viewport().height, configurable: true },
    outerWidth: { get: () => viewport().width, configurable: true },
    outerHeight: { get: () => viewport().height, configurable: true },
    devicePixelRatio: { get: () => viewport().scale, configurable: true },
    scrollX,
    scrollY,
    pageXOffset: scrollX,
    pageYOffset: scrollY,
  })
  Object.assign(ownWindow, {
    getSelection: () => ownDocument.getSelection(),
    matchMedia: mediaMatcher(core),
    scrollTo: (options: Parameters<ElementGeometry['scrollTo']>[0], y?: number) =>
      scrolling()?.scrollTo(options, y),
    addEventListener: EventTarget.prototype.addEventListener.bind(ownWindow),
    removeEventListener: EventTarget.prototype.removeEventListener.bind(ownWindow),
    dispatchEvent: EventTarget.prototype.dispatchEvent.bind(ownWindow),
  })
  // the numbers, since a host can update its viewport object in place
  let { width, height } = viewport()
  return core.observeStyleViewport(() => {
    const next = viewport()
    const reportMediaChanges = collectMediaChanges(core)
    if (next.width !== width || next.height !== height) {
      width = next.width
      height = next.height
      const event = new Event('resize')
      event.isTrusted = true
      dispatchOuter(event, ownWindow)
    }
    reportMediaChanges()
  })
}

export function installDOMGlobals(core: Viewport, focus?: () => PeachInstance | null) {
  const window = globalThis
  installEventGlobals(window)
  installFileList()
  if (!formDataInstalled && typeof globalThis.FormData === 'function') {
    installDOMFormData()
    formDataInstalled = true
  }
  if (core.localStorage) installDOMStorage(core.localStorage)
  setOuterTargets(() => [document, window])
  documentViewport = () => core.styleViewport()
  documentFocus = focus
  windowCore = core
  // an accessor lets the hosted guest proxy return its own window identity.
  if (!Object.hasOwn(window, 'window'))
    Object.defineProperty(window, 'window', { get: () => window })
  Object.assign(window, {
    ...elementInterfaces,
    Range: PeachRange,
    getComputedStyle,
    DOMMatrixReadOnly,
    DOMRect,
    DOMRectList,
    DOMRectReadOnly,
    IntersectionObserver,
    IntersectionObserverEntry,
    MediaQueryList,
    MediaQueryListEvent,
    MutationObserver,
    MutationRecord,
    ResizeObserver,
    ResizeObserverEntry,
  })
  // a reload installs again over the previous run's globals
  stopViewport?.()
  stopViewport = defineWindow(window, core, document, () => document.scrollingElement)
}

// a core without a viewport, such as a headless root's, renders in the global window
const ownsViewport = (core: PeachCore): core is PeachCore & Viewport =>
  !!core.styleViewport && !!core.observeStyleViewport && !!core.mediaMatch

// a root's document.defaultView: the global window when the root renders in it, else a
// view for the root's own desktop window that every other global shows through
export function rootWindow(
  core: PeachCore,
  ownDocument: WindowDocument,
  scrolling: () => ElementGeometry | null,
) {
  let view: object | undefined
  let stop: (() => void) | undefined
  return {
    get(): object {
      if (core === windowCore || !ownsViewport(core)) return globalThis
      if (view) return view
      const created: object = Object.create(globalThis)
      Object.defineProperty(created, 'window', { value: created })
      stop = defineWindow(created, core, ownDocument, scrolling)
      return (view = created)
    },
    release: () => stop?.(),
  }
}
