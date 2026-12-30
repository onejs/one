import { PurchaseConnectionError } from '../errors'
import { rethrowNativeError } from '../nativeError'
import { createNativeService, isAndroid, isIOS } from '../serviceDriver.native'
import { validateCallback } from '../validateCallback'
import type { OnePurchases } from '../specs/OnePurchases.nitro'
import type {
  PurchaseFinishOptions,
  PurchaseProduct,
  PurchaseResult,
  PurchaseSyncResult,
  PurchaseTransaction,
  PurchaseUpdate,
} from './contracts'

export type {
  PurchaseFinishOptions,
  PurchaseProduct,
  PurchaseProductType,
  PurchaseResult,
  PurchaseSyncResult,
  PurchaseStatus,
  PurchaseSyncStatus,
  PurchaseTransaction,
  PurchaseUpdate,
  PurchaseUpdateStatus,
} from './contracts'

let hybrid: OnePurchases | undefined

function native(): OnePurchases {
  if (!isIOS() && !isAndroid()) {
    throw new Error('Purchases requires an iOS or Android native build')
  }
  hybrid ??= createNativeService<OnePurchases>('OnePurchases')
  return hybrid
}

function getProducts(productIds: string[]): Promise<PurchaseProduct[]> {
  return native().getProducts(productIds).catch(rethrowNativeError)
}

function purchase(productId: string, appAccountToken?: string): Promise<PurchaseResult> {
  return native().purchase(productId, appAccountToken).catch(rethrowNativeError)
}

function getCurrentEntitlements(): Promise<PurchaseTransaction[]> {
  return native().getCurrentEntitlements().catch(rethrowNativeError)
}

function getUnfinishedTransactions(): Promise<PurchaseTransaction[]> {
  return native().getUnfinishedTransactions().catch(rethrowNativeError)
}

function finishTransaction(
  transactionId: string,
  options?: PurchaseFinishOptions,
): Promise<void> {
  return native()
    .finishTransaction(transactionId, options?.consume === true)
    .catch(rethrowNativeError)
}

function addTransactionListener(onUpdate: (update: PurchaseUpdate) => void): () => void {
  validateCallback(onUpdate, 'Purchases.addTransactionListener requires a function')
  return native().addTransactionListener(onUpdate)
}

function sync(): Promise<PurchaseSyncResult> {
  return native()
    .sync()
    .then(
      (cancelled) => ({ status: cancelled ? 'cancelled' : 'synced' }),
      rethrowNativeError,
    )
}

function showManageSubscriptions(): Promise<void> {
  return native().showManageSubscriptions().catch(rethrowNativeError)
}

export const Purchases = Object.freeze({
  ConnectionError: PurchaseConnectionError,
  getProducts,
  purchase,
  getCurrentEntitlements,
  getUnfinishedTransactions,
  finishTransaction,
  addTransactionListener,
  sync,
  showManageSubscriptions,
})
