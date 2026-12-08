import type { QuickActionItem } from '../quick-actions/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneQuickActions extends HybridObject<{
  ios: 'swift'
  android: 'kotlin'
}> {
  setItems(items: QuickActionItem[]): Promise<void>
  getItems(): Promise<QuickActionItem[]>
  getInitialAction(): string | undefined
  clearInitialAction(): void
  addListener(listener: (value: string) => void): () => void
}
