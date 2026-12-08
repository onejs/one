package dev.onejs.one

// One's android interface, as packages/one/android declares it
interface OneNativeSourceDispatch {
    val contractHash: String
    suspend fun call(module: String, method: String, argsJson: String): String
}
