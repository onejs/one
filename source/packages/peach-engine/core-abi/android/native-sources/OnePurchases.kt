package dev.onejs.store

import android.app.Activity
import java.util.function.BiConsumer
import java.util.function.BooleanSupplier
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject

class OnePurchases(activity: Activity, active: BooleanSupplier, private val emit: BiConsumer<String, String>) {
    private val billing = PlayBilling(activity.applicationContext, { activity }, { active.asBoolean })
    private var remove: (() -> Unit)? = null

    private fun PlayBilling.Transaction.json() = JSONObject()
        .put("id", token).put("originalId", token).put("productId", productId)
        .put("productType", type).put("purchaseDateMs", time).put("jws", jws)

    fun call(method: String, options: JSONObject, reply: BiConsumer<String?, String?>) {
        billing.scope.launch {
            try {
                val result = when (method) {
                    "getProducts" -> {
                        val ids = options.getJSONArray("productIds")
                        JSONArray(billing.getProducts(Array(ids.length()) { ids.getString(it) }).map {
                            JSONObject().put("id", it.details.productId).put("type", it.type)
                                .put("displayName", it.details.name).put("description", it.details.description)
                                .put("displayPrice", it.price).put("currencyCode", it.currency).put("introPrice", it.introPrice)
                        })
                    }
                    "purchase" -> {
                        val token = if (options.isNull("appAccountToken")) null else options.getString("appAccountToken")
                        val purchase = billing.purchase(options.getString("productId"), token)
                        JSONObject().put("status", purchase.status).put("transaction", purchase.transaction?.json())
                    }
                    "getCurrentEntitlements" -> JSONArray(billing.getCurrentEntitlements().map { it.json() })
                    "getUnfinishedTransactions" -> JSONArray(billing.getUnfinishedTransactions().map { it.json() })
                    "finishTransaction" -> billing.finishTransaction(options.getString("transactionId"), options.optBoolean("consume"))
                    "sync" -> billing.sync()
                    "showManageSubscriptions" -> billing.showManageSubscriptions()
                    "listen" -> {
                        remove = billing.listen {
                            val update = JSONObject().put("status", if (it.transaction == null) "unverified" else "verified")
                                .put("transaction", it.transaction?.json()).put("error", it.error)
                            emit.accept("@one/Purchases", update.toString())
                        }
                        billing.resume()
                    }
                    "unlisten" -> {
                        remove?.invoke()
                        remove = null
                    }
                    else -> error("Unknown Purchases method $method")
                }
                reply.accept(if (result == Unit) "null" else result.toString(), null)
            } catch (error: Exception) {
                reply.accept(null, error.message ?: error.toString())
            }
        }
    }

    fun resume() = billing.resume()
    fun close() = billing.close()
}
