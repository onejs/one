import { LiveActivities as unavailableLiveActivities } from './unavailable'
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

function androidLimit(operation: string): Error {
  return new Error(`${operation} requires an iOS native build`)
}

export const Widgets = Object.freeze({
  write(_data: WidgetData): Promise<void> {
    return Promise.reject(androidLimit('Widgets.write'))
  },
  writeView(_view: ReactNode): Promise<void> {
    return Promise.reject(androidLimit('Widgets.writeView'))
  },
  claimActions(): Promise<WidgetActionEvent[]> {
    return Promise.reject(androidLimit('Widgets.claimActions'))
  },
  onAction(_listener: (event: WidgetActionEvent) => void): () => void {
    throw androidLimit('Widgets.onAction')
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
