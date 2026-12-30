import { androidListener, callAndroidService } from '../androidService'
import { PurchaseConnectionError } from '../errors'
import { validateCallback } from '../validateCallback'
import type { PurchaseUpdate } from './contracts'
import type { Purchases as NativePurchases } from './index.native'

function call<T>(method: string, options?: object): Promise<T> {
  return callAndroidService('Purchases', method, options)
}

const listen = androidListener(
  'Purchases',
  (event): event is PurchaseUpdate =>
    typeof event === 'object' &&
    event !== null &&
    'status' in event &&
    (event.status === 'verified' || event.status === 'unverified'),
)

const purchases: typeof NativePurchases = {
  ConnectionError: PurchaseConnectionError,
  getProducts: (productIds) => call('getProducts', { productIds }),
  purchase: (productId, appAccountToken) =>
    call('purchase', { productId, appAccountToken }),
  getCurrentEntitlements: () => call('getCurrentEntitlements'),
  getUnfinishedTransactions: () => call('getUnfinishedTransactions'),
  finishTransaction: (transactionId, options) =>
    call('finishTransaction', { transactionId, consume: options?.consume === true }),
  sync: () => call('sync').then(() => ({ status: 'synced' })),
  showManageSubscriptions: () => call('showManageSubscriptions'),
  addTransactionListener(listener) {
    validateCallback(listener, 'Purchases.addTransactionListener requires a function')
    return listen(listener)
  },
}

export const Purchases = Object.freeze(purchases)
