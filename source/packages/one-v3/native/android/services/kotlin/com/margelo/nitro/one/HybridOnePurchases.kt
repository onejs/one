package com.margelo.nitro.one

import com.facebook.react.bridge.LifecycleEventListener
import com.facebook.react.common.LifecycleState
import com.margelo.nitro.NitroModules
import com.margelo.nitro.core.Promise
import dev.onejs.store.PlayBilling

class HybridOnePurchases : HybridOnePurchasesSpec(), LifecycleEventListener {
    private val context = checkNotNull(NitroModules.applicationContext)
    private val billing = PlayBilling(context, { context.currentActivity }, { context.lifecycleState == LifecycleState.RESUMED })

    init { context.addLifecycleEventListener(this) }

    private fun String.productType() = if (this == "autoRenewable") PurchaseProductType.AUTORENEWABLE
        else PurchaseProductType.NONCONSUMABLE

    private fun PlayBilling.Transaction.native() =
        PurchaseTransaction(token, token, productId, type.productType(), time.toDouble(), null, null, jws)

    private fun <T> call(block: suspend PlayBilling.() -> T) = Promise.async(billing.scope) {
        try {
            billing.block()
        } catch (failure: PlayBilling.Failure) {
            throw OneNativeError(checkNotNull(failure.message))
        }
    }

    override fun getProducts(productIds: Array<String>) = call {
        getProducts(productIds).map {
            PurchaseProduct(it.details.productId, it.type.productType(), it.details.name, it.details.description,
                it.price, it.currency, it.introPrice)
        }.toTypedArray()
    }

    override fun purchase(productId: String, appAccountToken: String?) = call {
        val result = purchase(productId, appAccountToken)
        PurchaseResult(PurchaseStatus.valueOf(result.status.uppercase()), result.transaction?.native())
    }

    override fun getCurrentEntitlements() = call { getCurrentEntitlements().map { it.native() }.toTypedArray() }
    override fun getUnfinishedTransactions() = call { getUnfinishedTransactions().map { it.native() }.toTypedArray() }
    override fun finishTransaction(transactionId: String, consume: Boolean?) =
        call { finishTransaction(transactionId, consume == true) }
    override fun sync() = call {
        sync()
        false
    }
    override fun showManageSubscriptions() = call { showManageSubscriptions() }

    override fun addTransactionListener(onUpdate: (PurchaseUpdate) -> Unit) = billing.listen {
        val status = if (it.transaction == null) PurchaseUpdateStatus.UNVERIFIED else PurchaseUpdateStatus.VERIFIED
        onUpdate(PurchaseUpdate(status, it.transaction?.native(), it.error))
    }

    override fun onHostResume() = billing.resume()
    override fun onHostPause() {}
    override fun onHostDestroy() = billing.cancelCheckout()
    override fun dispose() {
        context.removeLifecycleEventListener(this)
        billing.close()
        super.dispose()
    }
}
