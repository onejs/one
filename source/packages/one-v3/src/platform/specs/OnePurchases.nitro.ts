import type {
  PurchaseProductType,
  PurchaseProduct,
  PurchaseTransaction,
  PurchaseStatus,
  PurchaseResult,
  PurchaseUpdateStatus,
  PurchaseUpdate,
} from '../purchases/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OnePurchases extends HybridObject<{ ios: 'swift'; android: 'kotlin' }> {
  getProducts(productIds: string[]): Promise<PurchaseProduct[]>
  purchase(productId: string, appAccountToken?: string): Promise<PurchaseResult>
  getCurrentEntitlements(): Promise<PurchaseTransaction[]>
  getUnfinishedTransactions(): Promise<PurchaseTransaction[]>
  finishTransaction(transactionId: string, consume?: boolean): Promise<void>
  addTransactionListener(onUpdate: (update: PurchaseUpdate) => void): () => void
  // true when the person closed the sign in
  sync(): Promise<boolean>
  showManageSubscriptions(): Promise<void>
}
