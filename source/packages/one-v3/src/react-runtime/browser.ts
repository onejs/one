import { isValue } from '../platform/valueBrand.web'
import { unitless } from '../style/unitless'
import {
  commitForm,
  dispatchFormChange,
  finishSelects,
  forgetForm,
  observeFormContainer,
  ownsFormProp,
  restoreForm,
  setChangeHandler,
} from './browserForms'
import { hasReactDOMPriority, registerDOMRenderer } from './flushRoots'
import { commitDepth, createRenderer } from './reconciler'
import { isDiscreteInputEvent, isInputEventType, runWithInput } from './renderDiagnostics'
import { scheduler } from './scheduler'
import type { HostProps, HydrationHost, MutationHost } from './hostContract'
import type {} from '@one/native-engine/types'
import type { ReactNode } from 'react'

type DOMContainer = Element | DocumentFragment | Document
type DOMNode = Element | Text
type DOMHostContext = { namespace: string } & (
  | { document: Document; container: null }
  | { document: null; container: Element | DocumentFragment }
)
type Stop = () => void
type Caret = readonly [Node, number, Node, number]
type HeldFocus = {
  readonly element: HTMLElement | SVGElement
  // undefined in editable text until it moves
  caret: Caret | null | undefined
}
// its first move reads the focus
type HostCommit = { changesPage: boolean; focus?: HeldFocus | null }
const SVG = 'http://www.w3.org/2000/svg'
const HTML = 'http://www.w3.org/1999/xhtml'
const bindings = new WeakMap<DOMNode, Map<string, Stop>>()
const hidden = new WeakMap<DOMNode, string>()
const pendingMounts = new WeakSet<Element | DocumentFragment>()
// by commitDepth, since an effect's cleanup can commit another root
const commits: HostCommit[] = []

const attributes: Readonly<Record<string, string>> = {
  className: 'class',
  htmlFor: 'for',
  acceptCharset: 'accept-charset',
  httpEquiv: 'http-equiv',
  tabIndex: 'tabindex',
  srcSet: 'srcset',
  crossOrigin: 'crossorigin',
}
// svg's presentation attributes are dashed, as react names them in camel case;
// svg's own camel-case attributes (viewBox, gradientTransform) pass through as named
const svgPresentation = new Set([
  'alignmentBaseline',
  'baselineShift',
  'clipPath',
  'clipRule',
  'colorInterpolation',
  'colorInterpolationFilters',
  'dominantBaseline',
  'fillOpacity',
  'fillRule',
  'floodColor',
  'floodOpacity',
  'fontFamily',
  'fontSize',
  'fontSizeAdjust',
  'fontStretch',
  'fontStyle',
  'fontVariant',
  'fontWeight',
  'imageRendering',
  'letterSpacing',
  'lightingColor',
  'markerEnd',
  'markerMid',
  'markerStart',
  'paintOrder',
  'pointerEvents',
  'shapeRendering',
  'stopColor',
  'stopOpacity',
  'strokeDasharray',
  'strokeDashoffset',
  'strokeLinecap',
  'strokeLinejoin',
  'strokeMiterlimit',
  'strokeOpacity',
  'strokeWidth',
  'textAnchor',
  'textDecoration',
  'textRendering',
  'transformOrigin',
  'unicodeBidi',
  'vectorEffect',
  'wordSpacing',
  'writingMode',
])
// attributes whose true and false are words, as react writes them: an empty
// draggable means the element's own default
const wordProperties = new Set(['draggable', 'contentEditable', 'spellCheck'])
const booleanProperties = new Set([
  'checked',
  'defaultChecked',
  'disabled',
  'multiple',
  'muted',
  'selected',
])

function setBinding(
  node: DOMNode,
  name: string,
  value: unknown,
  apply: (value: unknown) => void,
  initialize = true,
) {
  let current = bindings.get(node)
  current?.get(name)?.()
  current?.delete(name)
  if (!isValue(value)) {
    if (initialize) apply(value)
    return
  }
  if (!current) {
    current = new Map()
    bindings.set(node, current)
  }
  if (initialize) apply(value.get())
  current.set(
    name,
    value.subscribe(() => apply(value.get())),
  )
}

const emptyStyle: Readonly<Record<string, unknown>> = {}
const ownEnumerable = Object.prototype.propertyIsEnumerable

function isStyleRecord(input: unknown): input is Readonly<Record<string, unknown>> {
  return typeof input === 'object' && input !== null
}

function styleRecord(input: unknown) {
  return isStyleRecord(input) ? input : emptyStyle
}

function patchStyle(node: Element, previous: unknown, next: unknown) {
  if (!('style' in node) || !(node.style instanceof CSSStyleDeclaration)) return
  const style = node.style
  const current = bindings.get(node)
  const old = styleRecord(previous)
  const value = styleRecord(next)
  for (const name in old)
    if (Object.hasOwn(old, name) && !ownEnumerable.call(value, name)) {
      const key = 'style.' + name
      current?.get(key)?.()
      current?.delete(key)
      style.removeProperty(cssName(name))
    }
  for (const name in value) {
    if (!Object.hasOwn(value, name)) continue
    const nextValue = value[name]
    const previousValue = ownEnumerable.call(old, name) ? old[name] : undefined
    if (Object.is(previousValue, nextValue)) continue
    if (isValue(nextValue) || (current && current.has('style.' + name))) {
      setStyleValue(node, style, name, nextValue)
    } else {
      writeStyle(node, style, name, cssName(name), nextValue)
    }
  }
}

function setStyleValue(
  node: Element,
  style: CSSStyleDeclaration,
  name: string,
  value: unknown,
) {
  const property = cssName(name)
  setBinding(node, 'style.' + name, value, (sample) =>
    writeStyle(node, style, name, property, sample),
  )
}

function writeStyle(
  node: Element,
  style: CSSStyleDeclaration,
  name: string,
  property: string,
  sample: unknown,
) {
  const text =
    typeof sample === 'number' &&
    sample !== 0 &&
    !name.startsWith('--') &&
    !unitless.has(name)
      ? sample + 'px'
      : sample == null || typeof sample === 'boolean'
        ? ''
        : String(sample)
  if (property === 'display' && hidden.has(node)) hidden.set(node, text)
  else if (text === '') style.removeProperty(property)
  else style.setProperty(property, text)
}

function cssName(name: string): string {
  return name.startsWith('--')
    ? name
    : name
        .replace(/[A-Z]/g, (letter) => '-' + letter.toLowerCase())
        .replace(/^ms-/, '-ms-')
}

function validCaretOffset(node: Node, offset: number) {
  if (!node.isConnected || offset < 0) return false
  return offset <= (node instanceof CharacterData ? node.length : node.childNodes.length)
}

function focusOnPage(tree: Node): HeldFocus | null {
  let element =
    (tree instanceof ShadowRoot && tree.activeElement) || document.activeElement
  while (element?.shadowRoot?.activeElement) element = element.shadowRoot.activeElement
  if (
    element === document.body ||
    !(element instanceof HTMLElement || element instanceof SVGElement)
  )
    return null
  // firefox keeps the focused element of a frame the user has left, whose focus() would take the focus back
  if (window !== window.top && !document.hasFocus()) return null
  // isContentEditable updates the page's style first
  const editable =
    element instanceof HTMLElement &&
    (element.contentEditable === 'true' || element.contentEditable === 'plaintext-only')
  return { element, caret: editable ? undefined : null }
}

function caretIn(element: Element): Caret | null {
  const selection = getSelection()
  return selection?.anchorNode &&
    selection.focusNode &&
    element.contains(selection.anchorNode)
    ? [
        selection.anchorNode,
        selection.anchorOffset,
        selection.focusNode,
        selection.focusOffset,
      ]
    : null
}

function containsThroughShadow(parent: Node, node: Node): boolean {
  for (let at: Node = node; ;) {
    if (parent.contains(at)) return true
    const root = at.getRootNode()
    if (!(root instanceof ShadowRoot)) return false
    at = root.host
  }
}

function place(parent: Node, child: DOMNode, before: Node | null) {
  const commit = commits[commitDepth]
  // a browser takes the focus from an element that leaves its place, if only to move
  if (commit && commit.focus === undefined && child.parentNode)
    commit.focus = focusOnPage(child.getRootNode())
  const focus = commit?.focus
  // chromium lays the page out to read a selection
  if (focus && focus.caret === undefined && containsThroughShadow(child, focus.element))
    focus.caret = caretIn(focus.element)
  parent.insertBefore(child, before)
}

function setDOMProp(node: Element, name: string, value: unknown, previous: unknown) {
  if (name === 'ref' || name === 'children' || name === 'key' || name === 'autoFocus')
    return
  if (name === 'style') {
    patchStyle(node, previous, value)
    return
  }
  if (name === 'dangerouslySetInnerHTML') {
    if (typeof value === 'object' && value !== null && '__html' in value)
      node.innerHTML = String(value.__html ?? '')
    return
  }
  if (name.startsWith('on') && name.length > 2) {
    const capture = name.endsWith('Capture')
    let event = name.slice(2, capture ? -7 : undefined).toLowerCase()
    if (event === 'change') {
      setChangeHandler(node, capture, value)
      return
    }
    if (event === 'doubleclick') event = 'dblclick'
    if (event === 'focus') event = 'focusin'
    if (event === 'blur') event = 'focusout'
    let current = bindings.get(node)
    current?.get(name)?.()
    current?.delete(name)
    if (typeof value === 'function') {
      const ofFocus = event === 'focusin' || event === 'focusout'
      const listener = (native: Event) => {
        // as in react-dom, no handler hears the focus a commit moves as it changes the page
        if (ofFocus && commits[commitDepth]?.changesPage) return
        if (!('nativeEvent' in native))
          Object.defineProperty(native, 'nativeEvent', { value: native })
        try {
          if (isInputEventType(native.type)) runWithInput(() => value(native))
          else value(native)
        } finally {
          if (!capture && native.cancelBubble && (event === 'input' || event === 'click'))
            dispatchFormChange(native, true)
        }
      }
      if (!current) {
        current = new Map()
        bindings.set(node, current)
      }
      node.addEventListener(event, listener, capture)
      current.set(name, () => node.removeEventListener(event, listener, capture))
    }
    return
  }
  const attribute =
    attributes[name] ??
    (node.namespaceURI === SVG && svgPresentation.has(name) ? cssName(name) : name)
  if (
    typeof value === 'string' &&
    (previous == null || typeof previous === 'string') &&
    name !== 'value' &&
    name !== 'defaultValue' &&
    !booleanProperties.has(name)
  ) {
    node.setAttribute(attribute, value)
    return
  }
  if (
    (name === 'value' || name === 'checked' || name === 'defaultValue') &&
    ownsFormProp(node, name)
  ) {
    if (isValue(value) || isValue(previous))
      setBinding(node, name, value, () => restoreForm(node), false)
    return
  }
  const words =
    attribute.startsWith('aria-') ||
    attribute.startsWith('data-') ||
    wordProperties.has(name)
  setBinding(node, name, value, (sample) => {
    if (
      node.namespaceURI === HTML &&
      (booleanProperties.has(name) || name === 'value' || name === 'defaultValue') &&
      name in node
    ) {
      Reflect.set(node, name, booleanProperties.has(name) ? !!sample : (sample ?? ''))
    } else if (
      sample == null ||
      typeof sample === 'function' ||
      typeof sample === 'symbol' ||
      (sample === false && !words)
    ) {
      node.removeAttribute(attribute)
    } else {
      node.setAttribute(attribute, sample === true && !words ? '' : String(sample))
    }
  })
}

function patchProps(node: Element, previous: HostProps, next: HostProps) {
  for (const name in previous)
    if (Object.hasOwn(previous, name) && !Object.hasOwn(next, name))
      setDOMProp(node, name, undefined, previous[name])
  for (const name in next)
    if (Object.hasOwn(next, name) && !Object.is(previous[name], next[name]))
      setDOMProp(node, name, next[name], previous[name])
}

function parentElement(parent: DOMNode): Element {
  if (parent instanceof Element) return parent
  throw new Error('Text cannot contain DOM children')
}

function containerParent(container: DOMContainer) {
  return container instanceof Document ? container.body : container
}

function removeBindings(node: DOMNode) {
  for (const stop of bindings.get(node)?.values() ?? []) stop()
  bindings.delete(node)
  hidden.delete(node)
  forgetForm(node)
}

function setText(node: DOMNode, value: unknown) {
  const text = value == null || typeof value === 'boolean' ? '' : String(value)
  if (hidden.has(node)) hidden.set(node, text)
  else node.nodeValue = text
}

function scalarText(type: string, props: HostProps): string | null {
  const child = props.children
  if (typeof child !== 'string' && typeof child !== 'number' && typeof child !== 'bigint')
    return null
  if (
    props.dangerouslySetInnerHTML != null ||
    type === 'textarea' ||
    type === 'script' ||
    type === 'style'
  )
    return null
  return typeof child === 'string' ? child : String(child)
}

const host: MutationHost<DOMNode, DOMContainer, DOMHostContext> = {
  isContainer: (value): value is DOMContainer =>
    value instanceof Element ||
    value instanceof DocumentFragment ||
    value instanceof Document,
  getRootHostContext(container) {
    if (container instanceof Document)
      return { namespace: HTML, document: container, container: null }
    const namespace =
      container instanceof Element ? (container.namespaceURI ?? HTML) : HTML
    return { namespace, document: null, container }
  },
  getChildHostContext(context, tag) {
    const namespace =
      tag === 'foreignObject' ? HTML : tag === 'svg' ? SVG : context.namespace
    return namespace === context.namespace ? context : { ...context, namespace }
  },
  hoistContainer(type, props, { namespace, document, container }) {
    if (type !== 'title' && type !== 'meta' && type !== 'link') return null
    if (namespace === SVG || props.itemProp != null) return null
    if (
      type === 'link' &&
      (!props.rel ||
        !props.href ||
        props.rel === 'stylesheet' ||
        props.onLoad ||
        props.onError)
    )
      return null
    return (document ?? container.ownerDocument).head
  },
  createInstance(type, props, _container, context) {
    const namespace = type === 'svg' ? SVG : context.namespace
    const document = context.document ?? context.container.ownerDocument
    const singleton = context.document
      ? type === 'html'
        ? document.documentElement
        : type === 'head'
          ? document.head
          : type === 'body'
            ? document.body
            : null
      : null
    const element =
      singleton ??
      (namespace === HTML
        ? document.createElement(type)
        : document.createElementNS(namespace, type))
    if (singleton) patchProps(element, {}, props)
    else {
      for (const name of Object.keys(props)) {
        if (name === 'children' || name === 'ref') continue
        const value = props[name]
        if (value === undefined) continue
        if (name === 'className' && typeof value === 'string')
          element.setAttribute('class', value)
        else setDOMProp(element, name, value, undefined)
      }
    }
    const text = scalarText(type, props)
    if (text !== null) element.textContent = text
    if (type === 'input' || type === 'textarea' || type === 'select')
      commitForm(element, props)
    return element
  },
  createTextInstance: (text, _container, context) =>
    (context.document ?? context.container.ownerDocument).createTextNode(text),
  isBindableText: isValue,
  commitBindableText(instance, value) {
    setBinding(instance, 'text', value, (sample) => setText(instance, sample))
  },
  disposeInstance: removeBindings,
  shouldSetTextContent: (type, props) =>
    props.dangerouslySetInnerHTML != null || scalarText(type, props) !== null,
  resetTextContent: (node) => parentElement(node).replaceChildren(),
  getPublicInstance: (node) => node,
  commitMount(node, _type, props) {
    if (props.autoFocus && node instanceof HTMLElement) node.focus()
  },
  commitUpdate(node, type, previous, next) {
    const element = parentElement(node)
    patchProps(element, previous, next)
    if (type === 'input' || type === 'textarea' || type === 'select')
      commitForm(element, next, previous)
    if (
      Object.is(previous.children, next.children) &&
      previous.dangerouslySetInnerHTML == null
    )
      return
    const text = scalarText(type, next)
    if (text === null) return
    const child = element.firstChild
    if (child instanceof Text && !child.nextSibling) child.data = text
    else element.textContent = text
  },
  commitTextUpdate: (node, _previous, next) => setText(node, next),
  appendInitialChild(parent, child) {
    if (child.parentNode !== parent) parent.appendChild(child)
  },
  appendChild: (parent, child) => place(parent, child, null),
  insertBefore: place,
  removeChild: (parent, child) => {
    parent.removeChild(child)
  },
  removeChildren(parent, children) {
    if (parent.childNodes.length === children.length) parent.textContent = ''
    else for (const child of children) parent.removeChild(child)
  },
  appendChildToContainer(container, child) {
    if (container instanceof Document && child === container.documentElement) return
    if (!(container instanceof HTMLHeadElement && child instanceof Element))
      return place(containerParent(container), child, null)
    // the server sent this tag too
    for (const tag of container.getElementsByTagName(child.localName))
      if (!headTags.has(tag) && tag.isEqualNode(child)) {
        tag.remove()
        break
      }
    headTags.add(child)
    // the document takes its first title, so the page's goes before the layout's
    const title = child instanceof HTMLTitleElement && container.querySelector('title')
    place(container, child, title || null)
  },
  insertInContainerBefore: (container, child, before) => {
    if (container instanceof Document && child === container.documentElement) return
    const parent = containerParent(container)
    place(parent, child, before.parentNode === parent ? before : null)
  },
  removeChildFromContainer: (container, child) => {
    if (container instanceof Document && child === container.documentElement) return
    containerParent(container).removeChild(child)
  },
  prepareForCommit(container) {
    commits[commitDepth] = { changesPage: true }
    if (!(container instanceof Document) && pendingMounts.delete(container))
      container.replaceChildren()
    return null
  },
  resetAfterCommit() {
    finishSelects()
    const commit = commits[commitDepth]
    if (!commit) return
    if (commit.focus) {
      const { element, caret } = commit.focus
      commit.focus = null
      if (
        element.isConnected &&
        (document.activeElement === document.body || document.activeElement === null)
      ) {
        element.focus({ preventScroll: true })
        if (
          caret &&
          validCaretOffset(caret[0], caret[1]) &&
          validCaretOffset(caret[2], caret[3])
        )
          getSelection()?.setBaseAndExtent(...caret)
      }
    }
    commit.changesPage = false
  },
  hideInstance(node) {
    if (!(node instanceof HTMLElement || node instanceof SVGElement)) return
    hidden.set(node, node.style.display)
    node.style.setProperty('display', 'none', 'important')
  },
  unhideInstance(node) {
    if (!(node instanceof HTMLElement || node instanceof SVGElement)) return
    node.style.display = hidden.get(node) ?? ''
    hidden.delete(node)
  },
  hideTextInstance(node) {
    hidden.set(node, node.nodeValue ?? '')
    node.nodeValue = ''
  },
  unhideTextInstance(node) {
    node.nodeValue = hidden.get(node) ?? ''
    hidden.delete(node)
  },
}

const headTags = new WeakSet<Element>()

function isDOMNode(node: Node): node is DOMNode {
  return node instanceof Element || node instanceof Text
}

function hydratable(first: Node | null): DOMNode | null {
  for (let node = first; node; node = node.nextSibling) {
    if (node.nodeType === Node.COMMENT_NODE) continue
    if (
      node instanceof HTMLLinkElement &&
      (node.rel === 'preload' || node.rel === 'modulepreload')
    )
      continue
    if (isDOMNode(node)) return node
  }
  return null
}

const domHydration = {
  firstInContainer: (container) => hydratable(container.firstChild),
  firstChild: (node, hasChildren) =>
    !hasChildren && node instanceof HTMLTextAreaElement
      ? null
      : hydratable(node.firstChild),
  nextSibling: (node) => hydratable(node.nextSibling),
  matchesElement(node, type, context, props) {
    const namespace = type === 'svg' ? SVG : context.namespace
    if (
      !(node instanceof Element) ||
      node.namespaceURI !== namespace ||
      node.localName !== (namespace === HTML ? type.toLowerCase() : type)
    )
      return false
    const text = scalarText(type, props)
    if (text === null) return true
    const child = hydratable(node.firstChild)
    if (child === null) return text === ''
    return (
      child instanceof Text &&
      (!!props.suppressHydrationWarning || child.data === text) &&
      hydratable(child.nextSibling) === null
    )
  },
  matchesText: (node, text) =>
    node instanceof Text && (text === null || text === node.data),
  hydrateElement(node, props) {
    const element = parentElement(node)
    for (const name in props) {
      if (!Object.hasOwn(props, name)) continue
      const value = props[name]
      if (name === 'style') {
        if (!('style' in element) || !(element.style instanceof CSSStyleDeclaration))
          continue
        const styles = styleRecord(value)
        for (const key in styles) {
          if (!Object.hasOwn(styles, key)) continue
          const sample = styles[key]
          if (isValue(sample)) setStyleValue(element, element.style, key, sample)
        }
      } else if (name.startsWith('on') || isValue(value))
        setDOMProp(element, name, value, undefined)
    }
    commitForm(element, props, undefined, true)
  },
} satisfies Omit<HydrationHost<DOMNode, DOMContainer, DOMHostContext>, 'recover'>

function domRoot(
  container: DOMContainer,
  options: { identifierPrefix?: string; onUncaughtError?: (error: unknown) => void },
  hydration?: HydrationHost<DOMNode, DOMContainer, DOMHostContext>,
) {
  const runtime =
    process.env.NODE_ENV === 'development' ? globalThis.__oneNative : undefined
  const containers = new Map<DOMContainer, Stop>()
  const renderer = createRenderer(
    {
      ...host,
      getRootHostContext(container) {
        if (!containers.has(container))
          containers.set(container, observeFormContainer(container))
        return host.getRootHostContext(container)
      },
    },
    {
      scheduler,
      hasReactDOMPriority,
      // a trusted key, press or click is urgent whoever listens for it, as in React DOM
      hasEventPriority: () => {
        const { event } = globalThis
        return event !== undefined && isDiscreteInputEvent(event)
      },
      ...options,
      refreshFamily: runtime?.refreshFamily,
    },
  )
  const root = renderer.createRoot(container, hydration, 'concurrent')
  if (process.env.ONE_VERIFY_COMPONENTS === 'true')
    Reflect.set(container, '__oneVerifyComponents', () => root.componentNames())
  const unregister = registerDOMRenderer(renderer)
  const unsubscribe = runtime?.onRefresh((update) =>
    renderer.flushSync(() => root.refresh(update)),
  )
  return {
    render: (element: ReactNode) => root.render(element),
    unmount() {
      if (process.env.ONE_VERIFY_COMPONENTS === 'true')
        Reflect.deleteProperty(container, '__oneVerifyComponents')
      unsubscribe?.()
      for (const stop of containers.values()) stop()
      containers.clear()
      renderer.flushSync(() => root.render(null))
      unregister()
    },
  }
}

export function createOneDOMRoot(
  container: DOMContainer,
  onUncaughtError?: (error: unknown) => void,
) {
  if (!(container instanceof Document)) pendingMounts.add(container)
  return domRoot(container, { onUncaughtError })
}

export function hydrateOneDOMRoot(
  container: Element,
  element: ReactNode,
  options: {
    identifierPrefix?: string
    onRecoverableError?: (error: unknown) => void
  } = {},
) {
  const root = domRoot(
    container,
    { identifierPrefix: options.identifierPrefix },
    {
      ...domHydration,
      recover() {
        pendingMounts.add(container)
        const error = new Error('Server markup did not match the first One render')
        if (options.onRecoverableError) options.onRecoverableError(error)
        else console.error(error)
      },
    },
  )
  root.render(element)
  return root
}
