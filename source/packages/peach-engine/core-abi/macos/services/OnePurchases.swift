import Foundation
import NitroModules

// StoreKit here would sell as the host app, not the app it runs, so this answers as an
// iOS Simulator with no StoreKit configuration: no products, no transactions
final class HybridMacOnePurchases: HybridOnePurchasesSpec {
  func getProducts(productIds: [String]) throws -> Promise<[PurchaseProduct]> {
    guard !productIds.isEmpty, productIds.count <= 100,
      productIds.allSatisfy({ !$0.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty }),
      Set(productIds).count == productIds.count else {
      return Self.rejected("E_PURCHASE_INPUT", "getProducts: expected 1 to 100 distinct product ids")
    }
    return Promise.resolved(withResult: [])
  }

  func purchase(productId: String, appAccountToken: String?) throws -> Promise<PurchaseResult> {
    Self.rejected("E_PURCHASE_PRODUCT", "purchase: product not found")
  }

  func getCurrentEntitlements() throws -> Promise<[PurchaseTransaction]> { Promise.resolved(withResult: []) }

  func getUnfinishedTransactions() throws -> Promise<[PurchaseTransaction]> { Promise.resolved(withResult: []) }

  func finishTransaction(transactionId: String, consume: Bool?) throws -> Promise<Void> {
    Self.rejected("E_PURCHASE_NOT_UNFINISHED", "finishTransaction: no unfinished transaction with that id")
  }

  func addTransactionListener(onUpdate: @escaping (PurchaseUpdate) -> Void) throws -> () -> Void { {} }

  func sync() throws -> Promise<Void> {
    Self.rejected("E_PURCHASE_SYNC", "sync: the App Store is unavailable")
  }

  func showManageSubscriptions() throws -> Promise<Void> {
    Self.rejected("E_PURCHASE_FAILED", "showManageSubscriptions: the App Store is unavailable")
  }

  private static func rejected<T>(_ code: String, _ message: String) -> Promise<T> {
    Promise.rejected(withError: oneNativeError(code, "Purchases." + message))
  }
}
