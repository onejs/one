import { DOMPeer } from './peer'
import { DOM_PROTOCOL_VERSION, type DOMMessage, type DOMState } from './protocol'
import { DOMBridgeError, serializeData } from './serialize'
import type { DOMValue } from './types'

type Action = (...args: DOMValue[]) => unknown
type Serialized = {
  props: Record<string, DOMValue>
  actions: Map<string, Action>
  key: string
}
type Prepared = Serialized & { state: DOMState }
export type DOMHostMessage = DOMMessage | { type: 'document'; epoch?: string }

// function props become actions the page calls; everything else crosses as data
export function serializeProps(props: Record<string, unknown>): Serialized {
  const data: Record<string, DOMValue> = Object.create(null)
  const actions = new Map<string, Action>()
  for (const name of Object.keys(props).sort()) {
    const value = props[name]
    if (name === 'children' && value !== undefined)
      throw new DOMBridgeError(
        'props.children: children cannot cross the DOM boundary',
        'DOM_SERIALIZATION_ERROR',
      )
    if (typeof value === 'function')
      actions.set(name, (...args) => Reflect.apply(value, undefined, args))
    else if (value !== undefined)
      data[name] = serializeData(value, `props[${JSON.stringify(name)}]`)
  }
  return { props: data, actions, key: JSON.stringify([data, [...actions.keys()]]) }
}

/** react commits state here, so rendering a speculative update never replaces handlers. */
export class DOMNativeBridge {
  private sequence = 0
  private committed: Prepared
  private peer?: DOMPeer
  private documentEpoch?: string
  private ready = false
  private sentRevision = -1

  constructor(
    initial: Serialized,
    private send: (raw: string) => void,
    private notify: (message: DOMHostMessage) => void,
    private onFailure: (error: unknown) => void,
    private development = false,
  ) {
    this.committed = {
      ...initial,
      state: { revision: 0, props: initial.props, actions: [...initial.actions.keys()] },
    }
  }

  get epoch() {
    return this.documentEpoch
  }

  get state() {
    return this.committed.state
  }

  prepare(serialized: Serialized): Prepared {
    const state =
      serialized.key === this.committed.key
        ? this.committed.state
        : {
            revision: ++this.sequence,
            props: serialized.props,
            actions: [...serialized.actions.keys()],
          }
    return { ...serialized, state }
  }

  commit(prepared: Prepared) {
    this.committed = prepared
    this.reconcile()
  }

  // a document starts from the committed state its bootstrap carries
  startDocument(epoch: string) {
    this.dispose()
    const revision = this.committed.state.revision
    this.documentEpoch = epoch
    this.sentRevision = revision
    this.peer = new DOMPeer(
      epoch,
      'native',
      this.send,
      (name) => {
        if (!this.ready)
          throw new DOMBridgeError('DOM document is not ready', 'DOM_NOT_READY')
        return this.committed.actions.get(name)
      },
      (message) => {
        if (message.type === 'dispose') {
          this.dispose()
          return
        }
        if (message.type === 'ready') {
          if (this.ready || message.revision !== revision)
            throw new DOMBridgeError('Invalid DOM ready revision')
          this.ready = true
          this.reconcile()
        } else if (
          (!this.ready && message.type !== 'error') ||
          message.type === 'state'
        ) {
          throw new DOMBridgeError('Unexpected browser DOM message')
        }
        this.notify(message)
      },
      this.onFailure,
      this.development,
    )
    this.notify({ type: 'document', epoch })
  }

  private reconcile() {
    if (!this.ready || !this.peer || !this.documentEpoch) return
    if (this.committed.state.revision <= this.sentRevision) return
    this.peer.post({
      version: DOM_PROTOCOL_VERSION,
      epoch: this.documentEpoch,
      type: 'state',
      ...this.committed.state,
    })
    this.sentRevision = this.committed.state.revision
  }

  receive(raw: string) {
    try {
      this.peer?.receive(raw)
    } catch (error) {
      this.dispose()
      throw error
    }
  }

  createHandle(methods: string[]) {
    const peer = this.peer
    const handle: Record<string, (...args: unknown[]) => Promise<DOMValue | void>> =
      Object.create(null)
    for (const method of methods) {
      if (method === 'then')
        throw new DOMBridgeError('Imperative method name "then" is reserved')
      handle[method] = (...args) =>
        peer && this.ready
          ? peer.call(method, args)
          : Promise.reject(
              new DOMBridgeError('DOM document is not ready', 'DOM_NOT_READY'),
            )
    }
    return Object.freeze(handle)
  }

  dispose() {
    if (!this.peer) return
    this.peer.dispose()
    this.peer = undefined
    this.documentEpoch = undefined
    this.ready = false
    this.sentRevision = -1
    this.notify({ type: 'document' })
  }
}
