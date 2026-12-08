package com.margelo.nitro.one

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
import com.android.billingclient.api.PendingPurchasesParams
import com.android.billingclient.api.ProductDetails
import com.android.billingclient.api.Purchase
import com.android.billingclient.api.QueryProductDetailsParams
import com.android.billingclient.api.QueryPurchasesParams
import com.facebook.react.bridge.LifecycleEventListener
import com.facebook.react.common.LifecycleState
import com.margelo.nitro.NitroModules
import com.margelo.nitro.core.Promise
import java.security.GeneralSecurityException
import java.security.KeyFactory
import java.security.Signature
import java.security.spec.X509EncodedKeySpec
import java.util.UUID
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

class HybridOnePurchases : HybridOnePurchasesSpec(), LifecycleEventListener {
    private data class Offer(
        val details: ProductDetails,
        val type: PurchaseProductType,
        val token: String?,
        val price: String,
        val currency: String,
        val introPrice: String?,
    ) {
        fun product() = PurchaseProduct(details.productId, type, details.name, details.description, price, currency, introPrice)
    }

    private data class Owned(val purchase: Purchase, val type: PurchaseProductType)
    private data class Checkout(
        val productId: String,
        val response: CompletableDeferred<Pair<BillingResult, Purchase?>>,
    )

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val connection = Mutex()
    private val finishing = Mutex()
    private val updating = Mutex()
    private val listeners = mutableMapOf<UUID, (PurchaseUpdate) -> Unit>()
    private val delivered = mutableSetOf<Pair<String, String>>()
    private val context = checkNotNull(NitroModules.applicationContext)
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

    private suspend fun connect(operation: String) = connection.withLock {
        if (!connected) {
            val result = suspendCancellableCoroutine { continuation ->
                client.startConnection(object : BillingClientStateListener {
                    override fun onBillingSetupFinished(result: BillingResult) = continuation.resume(result)
                    override fun onBillingServiceDisconnected() {}
                })
            }
            requireOk(result, "E_PURCHASE_CONNECTION", operation)
            connected = true
        }
    }

    override fun getProducts(productIds: Array<String>) = Promise.async(scope) {
        if (productIds.isEmpty() || productIds.size > 100 ||
            productIds.any { it.isBlank() } || productIds.toSet().size != productIds.size
        ) {
            throw problem("E_PURCHASE_INPUT", "getProducts", "expected 1 to 100 distinct product ids")
        }
        val offers = queryOffers(productIds.toList(), "getProducts", "E_PURCHASE_PRODUCTS")
        productIds.mapNotNull { offers[it]?.product() }.toTypedArray()
    }

    override fun purchase(productId: String, appAccountToken: String?) = Promise.async(scope) {
        if (productId.isBlank()) throw problem("E_PURCHASE_INPUT", "purchase", "product id is required")
        if (appAccountToken != null && !uuid.matches(appAccountToken)) {
            throw problem("E_PURCHASE_INPUT", "purchase", "appAccountToken must be a UUID")
        }
        if (checkout != null) throw problem("E_PURCHASE_FAILED", "purchase", "another purchase is in progress")
        val running = Checkout(productId, CompletableDeferred())
        checkout = running
        try {
            val offer = queryOffers(listOf(productId), "purchase", "E_PURCHASE_FAILED")[productId]
                ?: throw problem("E_PURCHASE_PRODUCT", "purchase", "product not found")
            if (publicKey == null) {
                throw problem("E_PURCHASE_UNVERIFIED", "purchase", "configure native.app.android.playBillingPublicKey")
            }
            val activity = context.currentActivity
            if (activity == null || context.lifecycleState != LifecycleState.RESUMED || activity.isFinishing) {
                throw problem("E_PURCHASE_INACTIVE", "purchase", "app must be active")
            }
            val item = BillingFlowParams.ProductDetailsParams.newBuilder().setProductDetails(offer.details)
            offer.token?.let { item.setOfferToken(it) }
            val flow = BillingFlowParams.newBuilder().setProductDetailsParamsList(listOf(item.build()))
            appAccountToken?.let { flow.setObfuscatedAccountId(it) }
            val launched = client.launchBillingFlow(activity, flow.build())
            if (launched.responseCode == BillingResponseCode.USER_CANCELED) {
                PurchaseResult(PurchaseStatus.CANCELLED, null)
            } else {
                requireOk(launched, "E_PURCHASE_FAILED", "purchase")
                val (result, purchase) = running.response.await()
                when (result.responseCode) {
                    BillingResponseCode.USER_CANCELED -> PurchaseResult(PurchaseStatus.CANCELLED, null)
                    else -> {
                        requireOk(result, "E_PURCHASE_FAILED", "purchase")
                        when (purchase?.purchaseState) {
                            Purchase.PurchaseState.PENDING -> PurchaseResult(PurchaseStatus.PENDING, null)
                            Purchase.PurchaseState.PURCHASED -> {
                                verify(purchase, "purchase")
                                PurchaseResult(PurchaseStatus.PURCHASED, transaction(purchase, productId, offer.type))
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

    override fun getCurrentEntitlements() = Promise.async(scope) {
        transactions("getCurrentEntitlements") { true }
    }

    override fun getUnfinishedTransactions() = Promise.async(scope) {
        transactions("getUnfinishedTransactions") { !it.isAcknowledged }
    }

    override fun finishTransaction(transactionId: String) = Promise.async(scope) {
        if (transactionId.isBlank()) {
            throw problem("E_PURCHASE_INPUT", "finishTransaction", "transaction id must be a Play purchase token")
        }
        finishing.withLock {
            val operation = "finishTransaction"
            val owned = queryOwned(operation, "E_PURCHASE_FAILED").firstOrNull {
                it.purchase.purchaseToken == transactionId && !it.purchase.isAcknowledged
            } ?: throw problem("E_PURCHASE_NOT_UNFINISHED", operation, "no unfinished transaction with that id")
            verify(owned.purchase, operation)
            val params = AcknowledgePurchaseParams.newBuilder().setPurchaseToken(transactionId).build()
            val result = suspendCancellableCoroutine { continuation ->
                client.acknowledgePurchase(params) { continuation.resume(it) }
            }
            requireOk(result, "E_PURCHASE_FAILED", operation)
        }
    }

    override fun addTransactionListener(onUpdate: (PurchaseUpdate) -> Unit): () -> Unit {
        val id = UUID.randomUUID()
        scope.launch {
            val first = listeners.isEmpty()
            listeners[id] = onUpdate
            if (first) context.addLifecycleEventListener(this@HybridOnePurchases)
        }
        return {
            scope.launch {
                listeners.remove(id)
                if (listeners.isEmpty()) {
                    context.removeLifecycleEventListener(this@HybridOnePurchases)
                    delivered.clear()
                }
            }
        }
    }

    override fun sync() = Promise.async(scope) {
        updating.withLock {
            publish(queryOwned("sync", "E_PURCHASE_SYNC"))
        }
    }

    override fun showManageSubscriptions() = Promise.async(scope) {
        val intent = Intent(
            Intent.ACTION_VIEW,
            Uri.parse("https://play.google.com/store/account/subscriptions?package=${Uri.encode(context.packageName)}"),
        )
        val activity = context.currentActivity
        if (activity != null && !activity.isFinishing) {
            activity.startActivity(intent)
        } else {
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            context.startActivity(intent)
        }
    }

    override fun onHostResume() {
        scope.launch { refreshListeners() }
    }

    override fun onHostPause() {}
    override fun onHostDestroy() {
        checkout?.response?.cancel()
    }

    override fun dispose() {
        scope.cancel()
        context.removeLifecycleEventListener(this)
        client.endConnection()
        super.dispose()
    }

    private suspend fun refreshListeners() = updating.withLock {
        if (listeners.isEmpty()) return@withLock
        try {
            publish(queryOwned("addTransactionListener", "E_PURCHASE_FAILED"))
        } catch (_: OneNativeError) {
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
                    PurchaseUpdate(PurchaseUpdateStatus.VERIFIED, transaction(purchase, productId, type), null)
                } else {
                    PurchaseUpdate(PurchaseUpdateStatus.UNVERIFIED, null, "Play purchase signature could not be verified")
                }
                listeners.values.toList().forEach { it(update) }
            }
        }
        delivered.retainAll(current)
        delivered.addAll(current)
    }

    private suspend fun transactions(operation: String, include: (Purchase) -> Boolean): Array<PurchaseTransaction> =
        queryOwned(operation, "E_PURCHASE_FAILED").flatMap { (purchase, type) ->
            if (!include(purchase)) return@flatMap emptyList()
            verify(purchase, operation)
            purchase.products.map { transaction(purchase, it, type) }
        }.toTypedArray()

    private suspend fun queryOwned(operation: String, code: String): List<Owned> {
        connect(operation)
        return productTypes.flatMap { type ->
            val params = QueryPurchasesParams.newBuilder().setProductType(type).build()
            val (result, purchases) = suspendCancellableCoroutine { continuation ->
                client.queryPurchasesAsync(params) { result, purchases -> continuation.resume(result to purchases) }
            }
            requireOk(result, code, operation)
            val productType = if (type == ProductType.INAPP) PurchaseProductType.NONCONSUMABLE
                else PurchaseProductType.AUTORENEWABLE
            purchases.filter { it.purchaseState == Purchase.PurchaseState.PURCHASED && !it.isSuspended }
                .map { Owned(it, productType) }
        }
    }

    private suspend fun queryOffers(ids: List<String>, operation: String, code: String): Map<String, Offer> {
        connect(operation)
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
            return Offer(details, PurchaseProductType.NONCONSUMABLE, option.offerToken,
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
        return Offer(details, PurchaseProductType.AUTORENEWABLE, plan.offerToken,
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

    private fun transaction(purchase: Purchase, productId: String, type: PurchaseProductType) =
        PurchaseTransaction(
            purchase.purchaseToken,
            purchase.purchaseToken,
            productId,
            type,
            purchase.purchaseTime.toDouble(),
            null,
            null,
            JSONObject().put("originalJson", purchase.originalJson).put("signature", purchase.signature).toString(),
        )

    private fun requireOk(result: BillingResult, code: String, operation: String) {
        if (result.responseCode != BillingResponseCode.OK) {
            throw problem(code, operation, "Play Billing ${result.responseCode}: ${result.debugMessage}")
        }
    }

    private fun problem(code: String, operation: String, message: String) =
        OneNativeError(code, "Purchases.$operation: $message")

    private companion object {
        val productTypes = listOf(ProductType.INAPP, ProductType.SUBS)
        val uuid = Regex("[0-9a-fA-F]{8}(-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}")
    }
}
