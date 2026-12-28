import { isValue } from '../platform/valueBrand.web'
import { dispatchListeners, portalRoute } from './browserEvents'
import { isDocument, isElement, isFragment, isTag } from './domNodes'
import { flushDOMEventWork } from './flushRoots'
import { runWithInput } from './renderDiagnostics'
import type { HostProps } from './hostContract'

type Control = HTMLInputElement | HTMLTextAreaElement | HTMLSelectElement
type ValueTracker = { field: 'value' | 'checked'; value: string | boolean }
const propsByControl = new WeakMap<Control, HostProps>()
const trackers = new WeakMap<HTMLInputElement | HTMLTextAreaElement, ValueTracker>()
type Listener = (event: Event) => void
const captures = new WeakMap<EventTarget, Listener>()
const bubbles = new WeakMap<EventTarget, Listener>()
const containers = new WeakMap<EventTarget, number>()
let pendingChanges: Set<Control> | undefined
const pendingSelects = new Map<HTMLSelectElement, boolean | undefined>()
const changeEvents = ['input', 'change', 'click']

function control(node: EventTarget | null): node is Control {
  return isTag(node, 'input') || isTag(node, 'textarea') || isTag(node, 'select')
}

function checkable(node: HTMLInputElement | HTMLTextAreaElement) {
  return node.type === 'radio' || node.type === 'checkbox'
}

function currentValue(node: HTMLInputElement | HTMLTextAreaElement) {
  return isTag(node, 'input') && checkable(node) ? node.checked : node.value
}

function track(node: HTMLInputElement | HTMLTextAreaElement) {
  const field = checkable(node) ? 'checked' : 'value'
  const previous = trackers.get(node)
  if (previous?.field === field) return
  if (previous) {
    Reflect.deleteProperty(node, previous.field)
    trackers.delete(node)
  }
  const descriptor = Object.getOwnPropertyDescriptor(Object.getPrototypeOf(node), field)
  if (!descriptor?.get || !descriptor.set || Object.hasOwn(node, field)) return
  const { get, set, enumerable } = descriptor
  const tracker: ValueTracker = { field, value: currentValue(node) }
  // script writes go through the setter. browser edits change the underlying value directly.
  Object.defineProperty(node, field, {
    configurable: true,
    enumerable,
    get,
    set(value) {
      set.call(this, value)
      tracker.value = get.call(this)
    },
  })
  trackers.set(node, tracker)
}

function sample(value: unknown) {
  return isValue(value) ? value.get() : value
}

function selectOptions(node: HTMLSelectElement, value: unknown, defaults = false) {
  if (node.multiple) {
    const values = new Set(Array.isArray(value) ? value.map(String) : [])
    for (const option of node.options) {
      const selected = values.has(option.value)
      if (option.selected !== selected) option.selected = selected
      if (defaults && selected) option.defaultSelected = true
    }
  } else {
    const text = String(value)
    let first: HTMLOptionElement | undefined
    for (const option of node.options) {
      if (option.value === text) {
        option.selected = true
        if (defaults) option.defaultSelected = true
        return
      }
      if (!first && !option.disabled) first = option
    }
    if (first) first.selected = true
  }
}

export function ownsFormProp(
  node: Element,
  name: 'value' | 'checked' | 'defaultValue',
): node is Control {
  if (name === 'checked') return isTag(node, 'input')
  if (name === 'defaultValue') return isTag(node, 'select')
  return control(node)
}

export function restoreForm(node: Control, props = propsByControl.get(node)) {
  if (!props) return
  const value = sample(props.value)
  if (isTag(node, 'select')) {
    if (value != null) selectOptions(node, value)
    return
  }
  if (value != null) {
    const text = String(value)
    if (
      node.value !== text &&
      !(
        isTag(node, 'input') &&
        node.type === 'number' &&
        typeof value === 'number' &&
        node.value !== '' &&
        node.valueAsNumber === value
      )
    )
      node.value = text
    const initial =
      isTag(node, 'textarea') && props.defaultValue != null
        ? String(sample(props.defaultValue))
        : node.value
    if (node.defaultValue !== initial) node.defaultValue = initial
  }
  if (isTag(node, 'input')) {
    const checked = sample(props.checked)
    if (checked != null && node.checked !== !!checked) node.checked = !!checked
  }
}

export function commitForm(
  node: Element,
  props: HostProps,
  previous?: HostProps,
  hydrating = false,
) {
  if (!control(node)) return
  propsByControl.set(node, props)
  if (isTag(node, 'select')) {
    if (!hydrating)
      pendingSelects.set(node, previous && props.multiple !== previous.multiple)
  } else {
    if (!hydrating) {
      restoreForm(node, props)
      if (!previous && isTag(node, 'input') && props.checked != null)
        node.defaultChecked = !!sample(props.checked)
    }
    track(node)
  }
}

export function finishSelects() {
  if (!pendingSelects.size) return
  for (const [node, multipleChanged] of pendingSelects) {
    const props = propsByControl.get(node)!
    const value = sample(props.value)
    if (value != null) selectOptions(node, value)
    else if (multipleChanged !== false && props.defaultValue != null)
      selectOptions(node, sample(props.defaultValue), true)
    else if (multipleChanged) selectOptions(node, node.multiple ? [] : '')
  }
  pendingSelects.clear()
}

export function forgetForm(node: Node) {
  captures.delete(node)
  bubbles.delete(node)
  if (!control(node)) return
  propsByControl.delete(node)
  if (isTag(node, 'select')) pendingSelects.delete(node)
  else {
    const tracker = trackers.get(node)
    if (tracker) Reflect.deleteProperty(node, tracker.field)
    trackers.delete(node)
  }
}

export function setChangeHandler(node: Element, capture: boolean, value: unknown) {
  const listeners = capture ? captures : bubbles
  if (typeof value === 'function') listeners.set(node, (event) => value(event))
  else listeners.delete(node)
}

function isFormChange(event: Event) {
  const node = event.target
  if (!control(node)) return event.type === 'change'
  if (!propsByControl.has(node)) return false
  if (isTag(node, 'select') || node.type === 'file') return event.type === 'change'
  if (
    checkable(node)
      ? event.type !== 'click'
      : event.type !== 'input' && event.type !== 'change'
  )
    return false
  const tracker = trackers.get(node)
  const value = currentValue(node)
  const changed = !tracker || value !== tracker.value
  if (tracker) tracker.value = value
  return changed
}

function restoreGroup(node: Control) {
  const props = propsByControl.get(node)
  if (!props) return
  restoreForm(node, props)
  if (!isTag(node, 'input') || node.type !== 'radio' || !node.name) return
  const root = node.getRootNode()
  if (!(isDocument(root) || isFragment(root) || isElement(root))) return
  const group = root.querySelectorAll<HTMLInputElement>(
    `input[type="radio"][name="${CSS.escape(node.name)}"]`,
  )
  for (const peer of group) {
    if (peer !== node && peer.form === node.form) restoreForm(peer)
  }
  for (const peer of group) {
    const tracker = trackers.get(peer)
    if (tracker && peer.form === node.form) tracker.value = peer.checked
  }
}

export function dispatchFormChange(native: Event, stoppedBeforeRoot = false) {
  if (!control(native.target) && native.type !== 'change') return
  const actual = native.composedPath()
  if (
    (!stoppedBeforeRoot &&
      actual.find((node) => node !== undefined && containers.has(node)) !==
        native.currentTarget) ||
    !isFormChange(native)
  )
    return
  const outer = !pendingChanges
  const pending = (pendingChanges ??= new Set())
  if (control(native.target)) pending.add(native.target)
  const route = portalRoute(native, actual)
  const path = route ? [...route.nodes, ...route.outer] : actual
  const calls: [EventTarget, Listener][] = []
  for (let i = path.length - 1; i >= 0; i--) {
    const node = path[i]!
    const listener = captures.get(node)
    if (listener) calls.push([node, listener])
  }
  for (const node of path) {
    if (!node) continue
    const listener = bubbles.get(node)
    if (listener) calls.push([node, listener])
  }
  try {
    // all change handlers see the edit before a commit
    if (calls.length) runWithInput(() => dispatchListeners(native, 'change', calls))
  } finally {
    if (outer) {
      pendingChanges = undefined
      if (pending.size) {
        flushDOMEventWork()
        for (const node of pending) restoreGroup(node)
      }
    }
  }
}

export function observeFormContainer(container: EventTarget) {
  const count = containers.get(container) ?? 0
  if (!count)
    for (const type of changeEvents) container.addEventListener(type, dispatchFormChange)
  containers.set(container, count + 1)
  return () => {
    const remaining = containers.get(container)! - 1
    if (remaining) containers.set(container, remaining)
    else {
      containers.delete(container)
      for (const type of changeEvents)
        container.removeEventListener(type, dispatchFormChange)
    }
  }
}
