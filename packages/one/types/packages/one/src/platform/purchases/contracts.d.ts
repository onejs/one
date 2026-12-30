export type PurchaseProductType = 'consumable' | 'nonConsumable' | 'nonRenewable' | 'autoRenewable' | 'other';
export interface PurchaseFinishOptions {
    consume?: boolean;
}
export interface PurchaseProduct {
    id: string;
    type: PurchaseProductType;
    displayName: string;
    description: string;
    displayPrice: string;
    currencyCode?: string;
    introPrice?: string;
}
export interface PurchaseTransaction {
    id: string;
    originalId: string;
    productId: string;
    productType: PurchaseProductType;
    purchaseDateMs: number;
    expirationDateMs?: number;
    revocationDateMs?: number;
    jws: string;
}
export type PurchaseStatus = 'purchased' | 'cancelled' | 'pending';
export type PurchaseSyncStatus = 'synced' | 'cancelled';
export interface PurchaseSyncResult {
    status: PurchaseSyncStatus;
}
export interface PurchaseResult {
    status: PurchaseStatus;
    transaction?: PurchaseTransaction;
}
export type PurchaseUpdateStatus = 'verified' | 'unverified';
export interface PurchaseUpdate {
    status: PurchaseUpdateStatus;
    transaction?: PurchaseTransaction;
    error?: string;
}
