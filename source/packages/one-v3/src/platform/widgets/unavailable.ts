import { missingNativeBuild } from '../nativeError'
import {
  activityContentState,
  type ActivityContentState,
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
  type WidgetStyle,
  type ActivityView,
  type ActivityContentState,
} from './view'

export type { LiveActivityState, PushTokenEvent, WidgetActionEvent, WidgetData }

export const Widgets = Object.freeze({
  write(_data: WidgetData): Promise<void> {
    return Promise.resolve()
  },
  writeView(_view: ReactNode): Promise<void> {
    return Promise.resolve()
  },
  claimActions(): Promise<WidgetActionEvent[]> {
    return Promise.resolve([])
  },
  onAction(_listener: (event: WidgetActionEvent) => void): () => void {
    return () => {}
  },
})

export const LiveActivities = Object.freeze({
  contentState: activityContentState,
  start(_title: string, _state: LiveActivityState, _push = false): Promise<string> {
    return Promise.reject(missingNativeBuild('LiveActivities.start'))
  },
  startView(
    _title: string,
    _view: ActivityView,
    _push = false,
    _url?: string,
  ): Promise<string> {
    return Promise.reject(missingNativeBuild('LiveActivities.startView'))
  },
  update(_id: string, _state: LiveActivityState): Promise<void> {
    return Promise.resolve()
  },
  updateView(_id: string, _view: ActivityView): Promise<void> {
    return Promise.resolve()
  },
  end(_id: string): Promise<void> {
    return Promise.resolve()
  },
  pushToken(_id: string): Promise<string | null> {
    return Promise.resolve(null)
  },
  onPushToken(_listener: (event: PushTokenEvent) => void): () => void {
    return () => {}
  },
})
