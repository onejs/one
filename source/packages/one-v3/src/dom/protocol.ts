import { DOMBridgeError, serializeData } from './serialize'
import type { DOMError, DOMValue } from './types'

export const DOM_PROTOCOL_VERSION = 1

export type DOMState = {
  revision: number
  props: Record<string, DOMValue>
  actions: string[]
}

type Envelope = { version: typeof DOM_PROTOCOL_VERSION; epoch: string }
type DOMBootstrap = Envelope &
  DOMState & {
    entryId: string
    os: 'ios' | 'android'
  }

export type DOMResult =
  | { status: 'value'; value: DOMValue }
  | { status: 'void' }
  | { status: 'error'; error: DOMError }

export type DOMMessage = Envelope &
  (
    | { type: 'ready'; revision: number }
    | ({ type: 'state' } & DOMState)
    | { type: 'call'; requestId: string; name: string; args: DOMValue[] }
    | { type: 'result'; requestId: string; result: DOMResult }
    | { type: 'handle'; methods: string[] }
    | { type: 'size'; width: number; height: number }
    | { type: 'error'; error: DOMError }
    | { type: 'dispose' }
  )

function fail(message: string): never {
  throw new DOMBridgeError(message)
}

function object(value: DOMValue) {
  if (!value || typeof value !== 'object' || Array.isArray(value))
    fail('Expected a protocol object')
  return value
}

function keys(value: Record<string, DOMValue>, allowed: string[]) {
  for (const key of Object.keys(value)) {
    if (!allowed.includes(key)) fail(`Unexpected protocol field ${key}`)
  }
}

function text(value: DOMValue) {
  if (typeof value !== 'string' || !value) fail('Expected a nonempty protocol string')
  return value
}

function revision(value: DOMValue) {
  if (typeof value !== 'number' || !Number.isSafeInteger(value) || value < 0)
    fail('Invalid state revision')
  return value
}

function size(value: DOMValue) {
  if (typeof value !== 'number' || value < 0) fail('Invalid DOM size')
  return value
}

function names(value: DOMValue) {
  if (!Array.isArray(value)) fail('Expected a list of names')
  const list = value.map(text)
  if (new Set(list).size !== list.length) fail('Duplicate protocol names')
  return list
}

function state(data: Record<string, DOMValue>): DOMState {
  const props = object(data.props)
  const actions = names(data.actions)
  if (actions.some((name) => Object.hasOwn(props, name)))
    fail('A prop cannot also be an action')
  return { revision: revision(data.revision), props, actions }
}

function remoteError(value: DOMValue): DOMError {
  const data = object(value)
  keys(data, ['name', 'message', 'code', 'stack'])
  const { name, message, code, stack } = data
  if (typeof name !== 'string' || typeof message !== 'string')
    fail('Invalid remote error')
  if (Object.hasOwn(data, 'code') && typeof code !== 'string')
    fail('Invalid remote error')
  if (Object.hasOwn(data, 'stack') && typeof stack !== 'string')
    fail('Invalid remote error')
  return {
    name,
    message,
    code: typeof code === 'string' ? code : undefined,
    stack: typeof stack === 'string' ? stack : undefined,
  }
}

function result(value: DOMValue): DOMResult {
  const data = object(value)
  const { status } = data
  switch (status) {
    case 'value':
      keys(data, ['status', 'value'])
      if (!Object.hasOwn(data, 'value')) fail('Missing result value')
      return { status, value: data.value }
    case 'void':
      keys(data, ['status'])
      return { status }
    case 'error':
      keys(data, ['status', 'error'])
      return { status, error: remoteError(data.error) }
    default:
      return fail('Invalid result status')
  }
}

function envelope(value: Record<string, DOMValue>): Envelope {
  if (value.version !== DOM_PROTOCOL_VERSION) fail('Unsupported DOM protocol version')
  return { version: DOM_PROTOCOL_VERSION, epoch: text(value.epoch) }
}

export function parseBootstrap(value: unknown, entryId: string): DOMBootstrap {
  const data = object(serializeData(value))
  keys(data, ['version', 'entryId', 'os', 'epoch', 'revision', 'props', 'actions'])
  if (data.entryId !== entryId) fail('DOM entry identity mismatch')
  const { os } = data
  if (os !== 'ios' && os !== 'android') fail('Invalid DOM host platform')
  return { ...envelope(data), entryId, os, ...state(data) }
}

export function parseMessage(raw: string): DOMMessage {
  if (typeof raw !== 'string') fail('Expected a JSON protocol string')
  let value: unknown
  try {
    value = JSON.parse(raw)
  } catch {
    fail('Malformed DOM protocol JSON')
  }
  const data = object(serializeData(value))
  const base = envelope(data)
  const { type } = data
  const common = ['version', 'epoch', 'type']
  switch (type) {
    case 'ready':
      keys(data, [...common, 'revision'])
      return { ...base, type, revision: revision(data.revision) }
    case 'state':
      keys(data, [...common, 'revision', 'props', 'actions'])
      return { ...base, type, ...state(data) }
    case 'call':
      keys(data, [...common, 'requestId', 'name', 'args'])
      if (!Array.isArray(data.args)) fail('Expected call arguments')
      return {
        ...base,
        type,
        requestId: text(data.requestId),
        name: text(data.name),
        args: data.args,
      }
    case 'result':
      keys(data, [...common, 'requestId', 'result'])
      return {
        ...base,
        type,
        requestId: text(data.requestId),
        result: result(data.result),
      }
    case 'handle':
      keys(data, [...common, 'methods'])
      return { ...base, type, methods: names(data.methods) }
    case 'size':
      keys(data, [...common, 'width', 'height'])
      return { ...base, type, width: size(data.width), height: size(data.height) }
    case 'dispose':
      keys(data, common)
      return { ...base, type }
    case 'error':
      keys(data, [...common, 'error'])
      return { ...base, type, error: remoteError(data.error) }
    default:
      return fail('Unknown DOM message type')
  }
}
