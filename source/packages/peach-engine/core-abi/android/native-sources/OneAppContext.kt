package dev.onejs.one.app

import android.content.Context
import androidx.fragment.app.FragmentActivity

object OneAppContext {
    lateinit var applicationContext: Context

    // One's host activity while it lives; its lifecycle, activityResultRegistry and
    // addOnNewIntentListener give an SDK the rest of what it needs
    @Volatile
    var currentActivity: FragmentActivity? = null
}
