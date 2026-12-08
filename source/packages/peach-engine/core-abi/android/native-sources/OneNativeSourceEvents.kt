package dev.onejs.one.source

import java.util.concurrent.atomic.AtomicReference
import java.util.function.BiConsumer

object OneNativeSourceEvents {
    internal val sink = AtomicReference<BiConsumer<String, String>?>()

    @JvmStatic
    fun send(channel: String, argsJson: String) {
        sink.get()?.accept(channel, argsJson)
    }
}
