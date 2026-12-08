import { listenToDeviceEvent } from '@one/runtime/native/device-events'
import { callNativeSource } from '../native-source/index.native'
import {
  activityContentState,
  encodeActivityView,
  encodeWidgetView,
  type ActivityView,
} from './view'
import type {
  LiveActivityState,
  PushTokenEvent,
  WidgetActionEvent,
  WidgetData,
} from './types'
import type { ReactNode } from 'react'

export {
  WidgetUI,
  type ActivityContentState,
  type WidgetStyle,
  type ActivityView,
} from './view'
export type * from './types'

const module = 'OneWidgets.Service'

async function invoke(method: string, request: object = {}) {
  const result = await callNativeSource(module, method, [request], 'one-widgets-1')
  if (result && typeof result === 'object') {
    if ('error' in result) {
      const failure = result.error
      if (
        failure &&
        typeof failure === 'object' &&
        'code' in failure &&
        typeof failure.code === 'string' &&
        'message' in failure &&
        typeof failure.message === 'string'
      )
        throw Object.assign(new Error(failure.message), { code: failure.code })
    }
    if ('value' in result) return result.value
  }
  throw new Error('Invalid response from ' + module + '.' + method)
}

function readAction(value: unknown): WidgetActionEvent {
  if (
    value &&
    typeof value === 'object' &&
    'id' in value &&
    typeof value.id === 'string' &&
    'action' in value &&
    typeof value.action === 'string' &&
    'timestampMs' in value &&
    typeof value.timestampMs === 'number'
  ) {
    const actionValue = 'value' in value ? value.value : null
    if (actionValue === null || typeof actionValue === 'string')
      return {
        id: value.id,
        action: value.action,
        value: actionValue,
        timestampMs: value.timestampMs,
      }
  }
  throw new Error('Invalid widget action')
}

function observe(
  event: 'actions' | 'tokens',
  method: 'observeActions' | 'observeTokens',
) {
  let subscriptions = 0
  let changes = Promise.resolve()
  function update(enabled: boolean) {
    changes = changes
      .then(async () => {
        await invoke(method, { enabled })
      })
      .catch((error: unknown) => {
        console.error(error)
      })
  }
  return (listener: (value: unknown) => void) => {
    const unsubscribe = listenToDeviceEvent(
      'OneNativeSource.' + module + '.' + event,
      (args) => {
        if (Array.isArray(args)) listener(args[0])
      },
    )
    if (++subscriptions === 1) update(true)
    return () => {
      if (unsubscribe() && --subscriptions === 0) update(false)
    }
  }
}

const observeActions = observe('actions', 'observeActions')
const observeTokens = observe('tokens', 'observeTokens')

async function start(request: object) {
  const result = await invoke('start', request)
  if (typeof result !== 'string') throw new Error('Invalid Live Activity identifier')
  return result
}

export const Widgets = Object.freeze({
  async write(data: WidgetData) {
    await invoke('write', data)
  },
  async writeView(view: ReactNode) {
    await invoke('write', { layout: encodeWidgetView(view) })
  },
  async claimActions() {
    const result = await invoke('claimActions')
    if (!Array.isArray(result)) throw new Error('Invalid widget actions')
    return result.map(readAction)
  },
  onAction(listener: (event: WidgetActionEvent) => void) {
    return observeActions((value) => listener(readAction(value)))
  },
})

export const LiveActivities = Object.freeze({
  contentState: activityContentState,
  start(title: string, state: LiveActivityState, push = false) {
    return start({ title, ...state, push })
  },
  startView(title: string, view: ActivityView, push = false, url?: string) {
    return start({ title, layout: encodeActivityView(view), push, url })
  },
  async update(id: string, state: LiveActivityState) {
    await invoke('update', { id, ...state })
  },
  async updateView(id: string, view: ActivityView) {
    await invoke('update', { id, layout: encodeActivityView(view) })
  },
  async end(id: string) {
    await invoke('end', { id })
  },
  async pushToken(id: string) {
    const result = await invoke('pushToken', { id })
    if (result !== null && typeof result !== 'string')
      throw new Error('Invalid Live Activity push token')
    return result
  },
  onPushToken(listener: (event: PushTokenEvent) => void) {
    return observeTokens((value) => {
      if (
        value &&
        typeof value === 'object' &&
        'id' in value &&
        typeof value.id === 'string' &&
        'token' in value &&
        typeof value.token === 'string'
      )
        listener({ id: value.id, token: value.token })
    })
  },
})
