package dev.onejs.one.app

import androidx.annotation.Keep
import dev.onejs.one.OneNativeSourceDispatch
import dev.onejs.one.OneNativeSourceViewDispatch

// implemented by the generated root-package OneAppNativeSources object,
// which sits beside the glue classes it constructs.
@Keep
interface OneAppNativeSourceRegistry {
    val sourceIds: List<String>
    fun contractHash(sourceId: String): String
    fun dispatch(sourceId: String): OneNativeSourceDispatch
    fun views(sourceId: String): OneNativeSourceViewDispatch
    // module is "<sourceId>.<object>", as the generated javascript sends it
    fun call(module: String, method: String, argsJson: String, contractHash: String, reply: OneAppNativeSourceReply)
}
