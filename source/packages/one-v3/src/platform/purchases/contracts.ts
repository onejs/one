export type PurchaseProductType =
  | 'consumable'
  | 'nonConsumable'
  | 'nonRenewable'
  | 'autoRenewable'
  | 'other'

// Play has no consumable flag, so on Android the app says which purchases to consume;
// StoreKit knows each product's type and ignores it
export interface PurchaseFinishOptions {
  consume?: boolean
}

export interface PurchaseProduct {
  id: string
  type: PurchaseProductType
  displayName: string
  description: string
  displayPrice: string
  currencyCode?: string
  introPrice?: string
}

export interface PurchaseTransaction {
  // StoreKit uses a uint64 string. Google Play uses a purchase token.
  id: string
  originalId: string
  productId: string
  productType: PurchaseProductType
  purchaseDateMs: number
  expirationDateMs?: number
  revocationDateMs?: number
  // StoreKit JWS, or Google Play's JSON envelope with originalJson and signature.
  jws: string
}

export type PurchaseStatus = 'purchased' | 'cancelled' | 'pending'

export type PurchaseSyncStatus = 'synced' | 'cancelled'

export interface PurchaseSyncResult {
  status: PurchaseSyncStatus
}

export interface PurchaseResult {
  status: PurchaseStatus
  transaction?: PurchaseTransaction
}

export type PurchaseUpdateStatus = 'verified' | 'unverified'

export interface PurchaseUpdate {
  status: PurchaseUpdateStatus
  transaction?: PurchaseTransaction
  error?: string
}
