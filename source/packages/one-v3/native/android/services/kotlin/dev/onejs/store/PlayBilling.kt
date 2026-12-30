package dev.onejs.store

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.util.Base64
import com.android.billingclient.api.AcknowledgePurchaseParams
import com.android.billingclient.api.BillingClient
import com.android.billingclient.api.BillingClient.BillingResponseCode
import com.android.billingclient.api.BillingClient.ProductType
import com.android.billingclient.api.BillingClientStateListener
import com.android.billingclient.api.BillingFlowParams
import com.android.billingclient.api.BillingResult
import com.android.billingclient.api.ConsumeParams
import com.android.billingclient.api.PendingPurchasesParams
import com.android.billingclient.api.ProductDetails
import com.android.billingclient.api.Purchase
import com.android.billingclient.api.QueryProductDetailsParams
import com.android.billingclient.api.QueryPurchasesParams
import java.security.GeneralSecurityException
import java.security.KeyFactory
import java.security.Signature
import java.security.spec.X509EncodedKeySpec
import kotlin.coroutines.resume
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import org.json.JSONObject

class PlayBilling(
    private val context: Context,
    private val activity: () -> Activity?,
    private val active: () -> Boolean,
) {
    class Failure(message: String) : Exception(message)
    data class Transaction(val token: String, val productId: String, val type: String, val time: Long, val jws: String)
    data class Result(val status: String, val transaction: Transaction? = null)
    data class Update(val transaction: Transaction?, val error: String?)
    data class Offer(
        val details: ProductDetails,
        val type: String,
        val token: String?,
        val price: String,
        val currency: String,
        val introPrice: String?,
    )

    private data class Owned(val purchase: Purchase, val type: String)
    private data class Checkout(
        val productId: String,
        val response: CompletableDeferred<Pair<BillingResult, Purchase?>>,
    )

    val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val connection = Mutex()
    private val finishing = Mutex()
    private val updating = Mutex()
    private val listeners = mutableSetOf<(Update) -> Unit>()
    private val delivered = mutableSetOf<Pair<String, String>>()
    private var connected = false
    private var checkout: Checkout? = null

    private val client = BillingClient.newBuilder(context)
        .enablePendingPurchases(PendingPurchasesParams.newBuilder().enableOneTimeProducts().build())
        .enableAutoServiceReconnection()
        .setListener { result, purchases ->
            scope.launch {
                checkout?.let { running ->
                    val match = purchases?.firstOrNull { running.productId in it.products }
                    if (match != null || purchases.isNullOrEmpty() || result.responseCode != BillingResponseCode.OK) {
                        running.response.complete(result to match)
                    }
                }
                refreshListeners()
            }
        }
        .build()

    private val publicKey by lazy {
        val metadata = context.packageManager
            .getApplicationInfo(context.packageName, PackageManager.GET_META_DATA).metaData
        val encoded = metadata?.getString("one.playBilling.publicKey") ?: return@lazy null
        try {
            KeyFactory.getInstance("RSA").generatePublic(X509EncodedKeySpec(Base64.decode(encoded, Base64.DEFAULT)))
        } catch (_: GeneralSecurityException) {
            null
        } catch (_: IllegalArgumentException) {
            null
        }
    }

    private suspend fun connect(operation: String, code: String) = connection.withLock {
        if (!connected) {
            val result = suspendCancellableCoroutine { continuation ->
                client.startConnection(object : BillingClientStateListener {
                    override fun onBillingSetupFinished(result: BillingResult) = continuation.resume(result)
                    override fun onBillingServiceDisconnected() {}
                })
            }
            requireOk(result, code, operation)
            connected = true
        }
    }

    suspend fun getProducts(productIds: Array<String>): List<Offer> {
        if (productIds.isEmpty() || productIds.size > 100 ||
            productIds.any { it.isBlank() } || productIds.toSet().size != productIds.size
        ) {
            throw problem("E_PURCHASE_INPUT", "getProducts", "expected 1 to 100 distinct product ids")
        }
        val offers = queryOffers(productIds.toList(), "getProducts", "E_PURCHASE_PRODUCTS")
        return productIds.mapNotNull { offers[it] }
    }

    suspend fun purchase(productId: String, appAccountToken: String?): Result {
        if (productId.isBlank()) throw problem("E_PURCHASE_INPUT", "purchase", "product id is required")
        if (appAccountToken != null && !uuid.matches(appAccountToken)) {
            throw problem("E_PURCHASE_INPUT", "purchase", "appAccountToken must be a UUID")
        }
        if (checkout != null) throw problem("E_PURCHASE_FAILED", "purchase", "another purchase is in progress")
        val running = Checkout(productId, CompletableDeferred())
        checkout = running
        return try {
            val offer = queryOffers(listOf(productId), "purchase", "E_PURCHASE_FAILED")[productId]
                ?: throw problem("E_PURCHASE_PRODUCT", "purchase", "product not found")
            if (publicKey == null) {
                throw problem("E_PURCHASE_UNVERIFIED", "purchase", "configure native.app.android.playBillingPublicKey")
            }
            val activity = activity()
            if (activity == null || !active() || activity.isFinishing) {
                throw problem("E_PURCHASE_INACTIVE", "purchase", "app must be active")
            }
            val item = BillingFlowParams.ProductDetailsParams.newBuilder().setProductDetails(offer.details)
            offer.token?.let { item.setOfferToken(it) }
            val flow = BillingFlowParams.newBuilder().setProductDetailsParamsList(listOf(item.build()))
            appAccountToken?.let { flow.setObfuscatedAccountId(it) }
            val launched = client.launchBillingFlow(activity, flow.build())
            if (launched.responseCode == BillingResponseCode.USER_CANCELED) {
                Result("cancelled")
            } else {
                requireOk(launched, "E_PURCHASE_FAILED", "purchase")
                val (result, purchase) = running.response.await()
                when (result.responseCode) {
                    BillingResponseCode.USER_CANCELED -> Result("cancelled")
                    else -> {
                        requireOk(result, "E_PURCHASE_FAILED", "purchase")
                        when (purchase?.purchaseState) {
                            Purchase.PurchaseState.PENDING -> Result("pending")
                            Purchase.PurchaseState.PURCHASED -> {
                                verify(purchase, "purchase")
                                Result("purchased", transaction(purchase, productId, offer.type))
                            }
                            else -> throw problem("E_PURCHASE_RESULT", "purchase", "missing completed or pending purchase")
                        }
                    }
                }
            }
        } finally {
            checkout = null
        }
    }

    suspend fun getCurrentEntitlements() =
        transactions("getCurrentEntitlements") { true }

    suspend fun getUnfinishedTransactions() =
        transactions("getUnfinishedTransactions") { !it.isAcknowledged }

    // consuming frees a one-time product to be bought again; Play also consumes a purchase
    // an earlier finish only acknowledged, so a consumable bought before is never stuck
    suspend fun finishTransaction(transactionId: String, consume: Boolean) {
        if (transactionId.isBlank()) {
            throw problem("E_PURCHASE_INPUT", "finishTransaction", "transaction id must be a Play purchase token")
        }
        finishing.withLock {
            val operation = "finishTransaction"
            val owned = queryOwned(operation, "E_PURCHASE_FAILED").firstOrNull {
                it.purchase.purchaseToken == transactionId && (!it.purchase.isAcknowledged ||
                    (consume && it.type == "nonConsumable"))
            } ?: throw problem("E_PURCHASE_NOT_UNFINISHED", operation, "no unfinished transaction with that id")
            if (consume && owned.type != "nonConsumable") {
                throw problem("E_PURCHASE_INPUT", operation, "only a one-time product can be consumed")
            }
            verify(owned.purchase, operation)
            val result = suspendCancellableCoroutine { continuation ->
                if (consume) {
                    val params = ConsumeParams.newBuilder().setPurchaseToken(transactionId).build()
                    client.consumeAsync(params) { result, _ -> continuation.resume(result) }
                } else {
                    val params = AcknowledgePurchaseParams.newBuilder().setPurchaseToken(transactionId).build()
                    client.acknowledgePurchase(params) { continuation.resume(it) }
                }
            }
            requireOk(result, "E_PURCHASE_FAILED", operation)
        }
    }

    fun listen(listener: (Update) -> Unit): () -> Unit {
        scope.launch { listeners.add(listener) }
        return {
            scope.launch {
                listeners.remove(listener)
                if (listeners.isEmpty()) delivered.clear()
            }
        }
    }

    suspend fun sync() {
        updating.withLock {
            publish(queryOwned("sync", "E_PURCHASE_SYNC"))
        }
    }

    suspend fun showManageSubscriptions() {
        val intent = Intent(
            Intent.ACTION_VIEW,
            Uri.parse("https://play.google.com/store/account/subscriptions?package=${Uri.encode(context.packageName)}"),
        )
        val activity = activity()
        if (activity != null && !activity.isFinishing) {
            activity.startActivity(intent)
        } else {
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            context.startActivity(intent)
        }
    }

    fun resume() { scope.launch { refreshListeners() } }
    fun cancelCheckout() { checkout?.response?.cancel() }

    fun close() {
        scope.cancel()
        client.endConnection()
    }

    private suspend fun refreshListeners() = updating.withLock {
        if (listeners.isEmpty()) return@withLock
        try {
            publish(queryOwned("addTransactionListener", "E_PURCHASE_FAILED"))
        } catch (_: Failure) {
            // the next resume or purchase update retries the Play query.
        }
    }

    private fun publish(owned: List<Owned>) {
        if (listeners.isEmpty()) return
        val current = mutableSetOf<Pair<String, String>>()
        for ((purchase, type) in owned) {
            val verified = isVerified(purchase)
            for (productId in purchase.products) {
                val identity = purchase.purchaseToken to productId
                current.add(identity)
                if (identity in delivered) continue
                val update = if (verified) {
                    Update(transaction(purchase, productId, type), null)
                } else {
                    Update(null, "Play purchase signature could not be verified")
                }
                listeners.toList().forEach { it(update) }
            }
        }
        delivered.retainAll(current)
        delivered.addAll(current)
    }

    private suspend fun transactions(operation: String, include: (Purchase) -> Boolean): List<Transaction> =
        queryOwned(operation, "E_PURCHASE_FAILED").flatMap { (purchase, type) ->
            if (!include(purchase)) return@flatMap emptyList()
            verify(purchase, operation)
            purchase.products.map { transaction(purchase, it, type) }
        }

    private suspend fun queryOwned(operation: String, code: String): List<Owned> {
        connect(operation, code)
        return productTypes.flatMap { type ->
            val params = QueryPurchasesParams.newBuilder().setProductType(type).build()
            val (result, purchases) = suspendCancellableCoroutine { continuation ->
                client.queryPurchasesAsync(params) { result, purchases -> continuation.resume(result to purchases) }
            }
            requireOk(result, code, operation)
            val productType = if (type == ProductType.INAPP) "nonConsumable"
                else "autoRenewable"
            purchases.filter { it.purchaseState == Purchase.PurchaseState.PURCHASED && !it.isSuspended }
                .map { Owned(it, productType) }
        }
    }

    private suspend fun queryOffers(ids: List<String>, operation: String, code: String): Map<String, Offer> {
        connect(operation, code)
        return productTypes.flatMap { type ->
            val products = ids.map {
                QueryProductDetailsParams.Product.newBuilder().setProductId(it).setProductType(type).build()
            }
            val params = QueryProductDetailsParams.newBuilder().setProductList(products).build()
            val (result, details) = suspendCancellableCoroutine { continuation ->
                client.queryProductDetailsAsync(params) { result, details ->
                    continuation.resume(result to details.productDetailsList)
                }
            }
            requireOk(result, code, operation)
            details.mapNotNull(::offer)
        }.associateBy { it.details.productId }
    }

    private fun offer(details: ProductDetails): Offer? {
        if (details.productType == ProductType.INAPP) {
            val option = details.oneTimePurchaseOfferDetailsList.orEmpty()
                .filter { it.offerId == null && it.rentalDetails == null }
                .minByOrNull { it.purchaseOptionId.orEmpty() } ?: return null
            return Offer(details, "nonConsumable", option.offerToken,
                option.formattedPrice, option.priceCurrencyCode, null)
        }
        val plan = details.subscriptionOfferDetails.orEmpty()
            .filter {
                it.offerId == null && it.pricingPhases.pricingPhaseList.lastOrNull()?.recurrenceMode ==
                    ProductDetails.RecurrenceMode.INFINITE_RECURRING
            }
            .minByOrNull { it.basePlanId } ?: return null
        val phases = plan.pricingPhases.pricingPhaseList
        val price = phases.last()
        val introPrice = if (phases.size > 1) phases.first().formattedPrice else null
        return Offer(details, "autoRenewable", plan.offerToken,
            price.formattedPrice, price.priceCurrencyCode, introPrice)
    }

    private fun verify(purchase: Purchase, operation: String) {
        if (!isVerified(purchase)) {
            throw problem("E_PURCHASE_UNVERIFIED", operation, "Play purchase signature could not be verified")
        }
    }

    private fun isVerified(purchase: Purchase): Boolean {
        val key = publicKey ?: return false
        if (purchase.packageName != context.packageName || purchase.purchaseToken.isBlank()) return false
        return try {
            Signature.getInstance("SHA1withRSA").run {
                initVerify(key)
                update(purchase.originalJson.toByteArray(Charsets.UTF_8))
                verify(Base64.decode(purchase.signature, Base64.DEFAULT))
            }
        } catch (_: GeneralSecurityException) {
            false
        } catch (_: IllegalArgumentException) {
            false
        }
    }

    private fun transaction(purchase: Purchase, productId: String, type: String) =
        Transaction(purchase.purchaseToken, productId, type, purchase.purchaseTime,
            JSONObject().put("originalJson", purchase.originalJson).put("signature", purchase.signature).toString(),
        )

    private fun requireOk(result: BillingResult, code: String, operation: String) {
        val failure = when (result.responseCode) {
            BillingResponseCode.OK -> return
            BillingResponseCode.SERVICE_DISCONNECTED,
            BillingResponseCode.SERVICE_UNAVAILABLE,
            BillingResponseCode.NETWORK_ERROR -> "E_PURCHASE_CONNECTION"
            else -> code
        }
        throw problem(failure, operation, "Play Billing ${result.responseCode}: ${result.debugMessage}")
    }

    private fun problem(code: String, operation: String, message: String) =
        Failure("$code: Purchases.$operation: $message")

    private companion object {
        val productTypes = listOf(ProductType.INAPP, ProductType.SUBS)
        val uuid = Regex("[0-9a-fA-F]{8}(-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}")
    }
}
