package dev.onejs.onenative

import android.content.Context
import android.graphics.BlendMode
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.PorterDuff
import android.graphics.PorterDuffXfermode
import android.os.Build
import android.view.View
import android.widget.FrameLayout

class OneNativeMaskView(context: Context) : FrameLayout(context) {

  override fun onLayout(changed: Boolean, left: Int, top: Int, right: Int, bottom: Int) {
    // fabric owns mask and content bounds, including flattened descendants.
  }

  private val maskPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
      blendMode = BlendMode.DST_IN
    } else {
      @Suppress("DEPRECATION")
      xfermode = PorterDuffXfermode(PorterDuff.Mode.DST_IN)
    }
  }

  private val maskChild: View?
    get() = if (childCount > 0) getChildAt(0) else null

  override fun dispatchDraw(canvas: Canvas) {
    val mask = maskChild
    val w = width
    val h = height
    if (mask == null || w <= 0 || h <= 0) {
      super.dispatchDraw(canvas)
      return
    }

    val contentLayer = canvas.saveLayer(0f, 0f, w.toFloat(), h.toFloat(), null)
    super.dispatchDraw(canvas)
    // transparent pixels outside the mask child also clear the content.
    canvas.saveLayer(0f, 0f, w.toFloat(), h.toFloat(), maskPaint)
    canvas.translate(mask.left.toFloat(), mask.top.toFloat())
    mask.draw(canvas)
    canvas.restoreToCount(contentLayer)
  }

  override fun drawChild(canvas: Canvas, child: View, drawingTime: Long): Boolean =
    child !== maskChild && super.drawChild(canvas, child, drawingTime)

  override fun onDescendantInvalidated(child: View, target: View) {
    super.onDescendantInvalidated(child, target)
    invalidate()
  }
}
