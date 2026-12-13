import { callAndroidService } from '../androidService'
import { listenToDeviceService } from '../deviceService'
import { readAction } from './actions'
import { LiveActivities as unavailableLiveActivities } from './unavailable'
import { encodeWidgetView } from './view'
import type {
  LiveActivityState,
  PushTokenEvent,
  WidgetActionEvent,
  WidgetData,
} from './types'
import type { ActivityView } from './view'
import type { ReactNode } from 'react'

export {
  WidgetUI,
  type ActivityContentState,
  type WidgetStyle,
  type ActivityView,
} from './view'
export type * from './types'

// live activities are iOS only
function androidLimit(operation: string): Error {
  return new Error(`${operation} requires an iOS native build`)
}

let observers = 0

function observe(enabled: boolean) {
  callAndroidService('Widgets', 'observeActions', { enabled }).catch((error: unknown) => {
    console.error(error)
  })
}

// android draws no SF Symbols, so a layout that names one cannot render there
type EncodedNode = { type: string; children?: EncodedNode[] }

function rejectSymbols(node: EncodedNode) {
  if (node.type === 'image')
    throw new Error('WidgetUI.Image draws SF Symbols, which Android widgets do not have')
  for (const child of node.children ?? []) rejectSymbols(child)
}

export const Widgets = Object.freeze({
  async write(data: WidgetData): Promise<void> {
    await callAndroidService('Widgets', 'write', data)
  },
  async writeView(view: ReactNode): Promise<void> {
    const layout = encodeWidgetView(view)
    const root: EncodedNode = JSON.parse(layout)
    rejectSymbols(root)
    await callAndroidService('Widgets', 'write', { layout })
  },
  async claimActions(): Promise<WidgetActionEvent[]> {
    const actions = await callAndroidService<unknown[]>('Widgets', 'claimActions')
    return actions.map(readAction)
  },
  onAction(listener: (event: WidgetActionEvent) => void): () => void {
    const remove = listenToDeviceService(
      'Widgets/actions',
      (value): value is unknown => value !== undefined,
      (value) => listener(readAction(value)),
    )
    if (++observers === 1) observe(true)
    return () => {
      remove()
      if (--observers === 0) observe(false)
    }
  },
})

export const LiveActivities = Object.freeze({
  ...unavailableLiveActivities,
  start(_title: string, _state: LiveActivityState, _push = false): Promise<string> {
    return Promise.reject(androidLimit('LiveActivities.start'))
  },
  startView(
    _title: string,
    _view: ActivityView,
    _push = false,
    _url?: string,
  ): Promise<string> {
    return Promise.reject(androidLimit('LiveActivities.startView'))
  },
  update(_id: string, _state: LiveActivityState): Promise<void> {
    return Promise.reject(androidLimit('LiveActivities.update'))
  },
  updateView(_id: string, _view: ActivityView): Promise<void> {
    return Promise.reject(androidLimit('LiveActivities.updateView'))
  },
  end(_id: string): Promise<void> {
    return Promise.reject(androidLimit('LiveActivities.end'))
  },
  onPushToken(_listener: (event: PushTokenEvent) => void): () => void {
    throw androidLimit('LiveActivities.onPushToken')
  },
})
