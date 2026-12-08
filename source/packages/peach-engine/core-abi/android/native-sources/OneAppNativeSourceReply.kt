package dev.onejs.one.app

import androidx.annotation.Keep

@Keep
interface OneAppNativeSourceReply {
    fun resolve(json: String)
    fun reject(code: String, message: String)
}
