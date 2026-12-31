import type { DOMDocument } from '../../web/dom-window'
import type { PeachInstance } from '../../web/react-client'

type Target = PeachInstance | DOMDocument
type Kind = 'attributes' | 'characterData' | 'childList'
type Callback = (records: MutationRecord[], observer: MutationObserver) => void

type Registration = {
  observer: MutationObserver
  options: MutationObserverInit
  source?: Registration
}

const registrations = new WeakMap<Target, Set<Registration>>()
const pending = new Set<MutationObserver>()
let scheduled = false
export let observing = false
let enqueue: (observer: MutationObserver, record: MutationRecord) => void
let deliver: () => void
export let transferRegistrations: (parent: Target, removed: PeachInstance) => void

function forTarget(target: Target) {
  let found = registrations.get(target)
  if (!found) registrations.set(target, (found = new Set()))
  return found
}

function ancestors(target: Target): Iterable<Target> {
  return {
    *[Symbol.iterator]() {
      for (let node: Target | null = target; node;) {
        yield node
        node = 'parentNode' in node ? node.parentNode : null
      }
    },
  }
}

const nodeList = (nodes: PeachInstance[] = []) =>
  Object.assign(nodes, {
    item(index: number) {
      return nodes[index] ?? null
    },
  })

export class MutationRecord {
  readonly attributeNamespace = null
  readonly addedNodes
  readonly removedNodes

  constructor(
    readonly type: Kind,
    readonly target: Target,
    readonly oldValue: string | null,
    readonly attributeName: string | null,
    readonly previousSibling: PeachInstance | null,
    readonly nextSibling: PeachInstance | null,
    added?: PeachInstance[],
    removed?: PeachInstance[],
  ) {
    this.addedNodes = nodeList(added)
    this.removedNodes = nodeList(removed)
  }
}

export class MutationObserver {
  #records: MutationRecord[] = []
  #targets = new Set<WeakRef<Target>>()
  #transient = new Map<Registration, Set<Set<Registration>>>()
  #callback: Callback

  constructor(callback: Callback) {
    if (typeof callback !== 'function') throw new TypeError('Expected a callback')
    this.#callback = callback
  }

  observe(target: Target, options: MutationObserverInit = {}) {
    if (!target || ![1, 3, 9].includes(target.nodeType))
      throw new TypeError('Expected a node')
    const {
      childList = false,
      subtree = false,
      attributeOldValue,
      attributeFilter,
      characterDataOldValue,
      attributes = attributeOldValue !== undefined || attributeFilter !== undefined,
      characterData = characterDataOldValue !== undefined,
    } = options
    if (
      (!attributes && !characterData && !childList) ||
      (!attributes && (attributeOldValue || attributeFilter !== undefined)) ||
      (!characterData && characterDataOldValue)
    )
      throw new TypeError('Invalid mutation observation options')
    const normalized = {
      childList,
      subtree,
      attributes,
      attributeOldValue,
      attributeFilter:
        attributeFilter === undefined ? undefined : Array.from(attributeFilter, String),
      characterData,
      characterDataOldValue,
    }
    observing = true
    const found = forTarget(target)
    for (const registration of found) {
      if (registration.observer !== this || registration.source) continue
      this.#clearTransient(registration)
      registration.options = normalized
      return
    }
    found.add({ observer: this, options: normalized })
    this.#targets.add(new WeakRef(target))
  }

  disconnect() {
    for (const reference of this.#targets) {
      const target = reference.deref()
      const found = target && registrations.get(target)
      if (found)
        for (const registration of found)
          if (registration.observer === this) found.delete(registration)
    }
    this.#targets.clear()
    for (const source of this.#transient.keys()) this.#clearTransient(source)
    this.#records = []
  }

  takeRecords() {
    const records = this.#records
    this.#records = []
    return records
  }

  #clearTransient(source: Registration) {
    const targets = this.#transient.get(source)
    if (!targets) return
    for (const target of targets)
      for (const registration of target)
        if (registration.source === source) target.delete(registration)
    this.#transient.delete(source)
  }

  static {
    transferRegistrations = (parent, removed) => {
      if (!observing) return
      for (const node of ancestors(parent)) {
        for (const registration of registrations.get(node) ?? []) {
          if (!registration.options.subtree) continue
          const source = registration.source ?? registration
          const { observer } = source
          const found = forTarget(removed)
          let targets = observer.#transient.get(source)
          if (!targets) observer.#transient.set(source, (targets = new Set()))
          if (targets.has(found)) continue
          targets.add(found)
          found.add({ ...source, source })
          schedule(observer)
        }
      }
    }
    enqueue = (observer, record) => {
      observer.#records.push(record)
      schedule(observer)
    }
    deliver = () => {
      scheduled = false
      const observers = [...pending]
      pending.clear()
      for (const observer of observers) {
        const records = observer.takeRecords()
        for (const source of observer.#transient.keys()) observer.#clearTransient(source)
        if (!records.length) continue
        try {
          observer.#callback.call(observer, records, observer)
        } catch (error) {
          if (typeof globalThis.reportError === 'function') globalThis.reportError(error)
          else console.error(error)
        }
      }
    }
  }
}

function schedule(observer: MutationObserver) {
  pending.add(observer)
  if (scheduled) return
  scheduled = true
  queueMicrotask(deliver)
}

export function observesMutation(target: Target, type: Kind) {
  if (!observing) return false
  for (const node of ancestors(target)) {
    for (const { options } of registrations.get(node) ?? [])
      if (options[type] && (node === target || options.subtree)) return true
  }
  return false
}

export function recordMutation(
  target: Target,
  type: Kind,
  oldValue: string | null = null,
  name: string | null = null,
  previous: PeachInstance | null = null,
  next: PeachInstance | null = null,
  added?: PeachInstance,
  removed?: PeachInstance,
) {
  if (!observing) return
  const interested = new Map<MutationObserver, string | null>()
  for (const node of ancestors(target)) {
    for (const { observer, options } of registrations.get(node) ?? []) {
      if (!options[type] || (node !== target && !options.subtree)) continue
      if (
        options.attributeFilter &&
        name !== null &&
        !options.attributeFilter.includes(name)
      )
        continue
      if (
        (type === 'attributes' && options.attributeOldValue) ||
        (type === 'characterData' && options.characterDataOldValue)
      )
        interested.set(observer, oldValue)
      else if (!interested.has(observer)) interested.set(observer, null)
    }
  }
  for (const [observer, old] of interested)
    enqueue(
      observer,
      new MutationRecord(
        type,
        target,
        old,
        name,
        previous,
        next,
        added && [added],
        removed && [removed],
      ),
    )
}
