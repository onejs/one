import { rethrowNativeError } from '../nativeError'
import { createNativeService } from '../serviceDriver.native'
import { assertQuickActionItems, assertQuickActionListener } from './validate'
import type { OneQuickActions } from '../specs/OneQuickActions.nitro'
import type { QuickActionItem } from './contracts'

export type { QuickActionItem }

let hybrid: OneQuickActions | undefined

function native(): OneQuickActions {
  hybrid ??= createNativeService<OneQuickActions>('OneQuickActions')
  return hybrid
}

function setItems(items: QuickActionItem[]): Promise<void> {
  assertQuickActionItems(items)
  return native().setItems(items).catch(rethrowNativeError)
}

function getItems(): Promise<QuickActionItem[]> {
  return native().getItems().catch(rethrowNativeError)
}

function getInitialAction(): string | null {
  return native().getInitialAction() ?? null
}

function clearInitialAction(): void {
  native().clearInitialAction()
}

function addListener(listener: (id: string) => void): () => void {
  assertQuickActionListener(listener)
  return native().addListener(listener)
}

export const QuickActions = Object.freeze({
  setItems,
  getItems,
  getInitialAction,
  clearInitialAction,
  addListener,
})
