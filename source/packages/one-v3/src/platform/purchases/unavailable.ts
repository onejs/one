import { PurchaseConnectionError } from '../errors'
import { missingNativeBuild } from '../nativeError'
import { validateCallback } from '../validateCallback'
import type {
  PurchaseFinishOptions,
  PurchaseProduct,
  PurchaseResult,
  PurchaseSyncResult,
  PurchaseTransaction,
  PurchaseUpdate,
} from './contracts'

export type {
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

export const Purchases = Object.freeze({
  ConnectionError: PurchaseConnectionError,
  getProducts: (_productIds: string[]): Promise<PurchaseProduct[]> => Promise.resolve([]),
  purchase: (_productId: string, _appAccountToken?: string): Promise<PurchaseResult> =>
    Promise.reject(missingNativeBuild('Purchases.purchase')),
  getCurrentEntitlements: (): Promise<PurchaseTransaction[]> =>
    Promise.reject(missingNativeBuild('Purchases.getCurrentEntitlements')),
  getUnfinishedTransactions: (): Promise<PurchaseTransaction[]> =>
    Promise.reject(missingNativeBuild('Purchases.getUnfinishedTransactions')),
  finishTransaction: (
    _transactionId: string,
    _options?: PurchaseFinishOptions,
  ): Promise<void> => Promise.reject(missingNativeBuild('Purchases.finishTransaction')),
  addTransactionListener: (onUpdate: (update: PurchaseUpdate) => void): (() => void) => {
    validateCallback(onUpdate, 'Purchases.addTransactionListener requires a function')
    return () => {}
  },
  sync: (): Promise<PurchaseSyncResult> =>
    Promise.reject(missingNativeBuild('Purchases.sync')),
  showManageSubscriptions: (): Promise<void> =>
    Promise.reject(missingNativeBuild('Purchases.showManageSubscriptions')),
})
