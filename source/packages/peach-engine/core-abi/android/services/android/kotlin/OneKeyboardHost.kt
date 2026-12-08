package dev.onejs.keyboard

import android.content.res.Configuration
import android.view.View
import android.view.ViewTreeObserver
import android.widget.EditText
import com.facebook.react.bridge.JavaOnlyMap
import dev.onejs.keyboard.extensions.keyboardType
import dev.onejs.keyboard.traversal.FocusedInputHolder
import dev.onejs.keyboard.traversal.ViewHierarchyNavigator

class OneKeyboardHost(private val root: View) {
  private val focus = ViewTreeObserver.OnGlobalFocusChangeListener { _, focused ->
    if (focused is EditText) {
      FocusedInputHolder.set(focused)
      OneKeyboardBridge.onEvent?.let { emit ->
        val group = ViewHierarchyNavigator.findGroupAncestor(focused)
        val inputs = ViewHierarchyNavigator.getAllInputFields(group ?: root)
        emit("focusDidSet", JavaOnlyMap().apply {
          putInt("current", inputs.indexOf(focused))
          putInt("count", inputs.size)
        })
      }
    }
  }
  private val layout = View.OnLayoutChangeListener { _, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom ->
    if (right - left != oldRight - oldLeft || bottom - top != oldBottom - oldTop) {
      val density = root.resources.displayMetrics.density
      OneKeyboardBridge.onEvent?.invoke("windowDidResize", JavaOnlyMap().apply {
        putDouble("width", (right - left) / density.toDouble())
        putDouble("height", (bottom - top) / density.toDouble())
      })
    }
  }

  init {
    root.viewTreeObserver.addOnGlobalFocusChangeListener(focus)
    root.addOnLayoutChangeListener(layout)
  }

  fun transition(phase: Int, height: Float, duration: Long, target: Int) {
    val stage = when (phase) {
      0 -> "keyboardWill"
      2 -> "keyboardDid"
      else -> return
    }
    val emit = OneKeyboardBridge.onEvent ?: return
    val dark = root.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES
    emit(stage + if (height > 0) "Show" else "Hide", JavaOnlyMap().apply {
      putDouble("height", height.toDouble())
      putDouble("duration", duration.toDouble())
      putDouble("timestamp", System.currentTimeMillis().toDouble())
      putInt("target", target)
      putString("type", FocusedInputHolder.get().keyboardType)
      putString("appearance", if (dark) "dark" else "light")
    })
  }

  fun close() {
    root.viewTreeObserver.removeOnGlobalFocusChangeListener(focus)
    root.removeOnLayoutChangeListener(layout)
  }
}
