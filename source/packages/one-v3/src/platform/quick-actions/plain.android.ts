import { callAndroidService, callAndroidServiceSync } from '../androidService'
import { listenToDeviceService } from '../deviceService'
import { assertQuickActionItems, assertQuickActionListener } from './validate'
import type { QuickActionItem } from './contracts'

export type { QuickActionItem }

export const QuickActions = Object.freeze({
  setItems(items: QuickActionItem[]): Promise<void> {
    assertQuickActionItems(items)
    return callAndroidService('QuickActions', 'setItems', { items })
  },
  getItems: () => callAndroidService<QuickActionItem[]>('QuickActions', 'getItems'),
  getInitialAction: (): string | null =>
    callAndroidServiceSync<string | null>('QuickActions', 'getInitialAction'),
  clearInitialAction(): void {
    callAndroidServiceSync('QuickActions', 'clearInitialAction')
  },
  addListener(listener: (id: string) => void): () => void {
    assertQuickActionListener(listener)
    return listenToDeviceService(
      'QuickActions',
      (event): event is string => typeof event === 'string',
      listener,
    )
  },
})
