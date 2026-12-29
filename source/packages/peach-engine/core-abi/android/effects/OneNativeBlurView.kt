package dev.onejs.onenative

import android.content.Context
import android.graphics.Canvas
import android.graphics.Matrix
import android.graphics.Rect
import android.graphics.RenderEffect
import android.graphics.RenderNode
import android.graphics.Shader
import android.os.Build
import android.view.View
import android.view.ViewGroup
import android.view.ViewTreeObserver
import android.widget.FrameLayout

// drawChild reuses the child's display list, including its scroll, outline and render effects.
internal open class OneNativeBackdropGroup(context: Context) : FrameLayout(context) {
  fun recordChild(canvas: Canvas, child: View) {
    drawChild(canvas, child, drawingTime)
  }
}

// record only the content below the target, in its local coordinate system.
internal class OneNativeBackdrop(private val target: View) :
  View.OnAttachStateChangeListener, ViewTreeObserver.OnPreDrawListener {
  var effect: RenderEffect? = null
    set(value) {
      if (field === value) return
      field = value
      backdropNode?.setRenderEffect(value)
      target.invalidate()
    }
  private val visible = Rect()
  private val backdropPath = ArrayList<View>()
  private val orderedChildren = ArrayList<View>()
  private val targetMatrix = Matrix()
  private val inverseTargetMatrix = Matrix()
  private var backdropNode: RenderNode? = null

  init {
    target.addOnAttachStateChangeListener(this)
    if (target.isAttachedToWindow) onViewAttachedToWindow(target)
  }

  override fun onViewAttachedToWindow(view: View) {
    var current: View? = target
    while (current != null) {
      backdropPath.add(current)
      current = current.parent as? View
    }
    target.viewTreeObserver.addOnPreDrawListener(this)
  }

  override fun onViewDetachedFromWindow(view: View) {
    target.viewTreeObserver.takeIf { it.isAlive }?.removeOnPreDrawListener(this)
    backdropNode?.discardDisplayList()
    backdropPath.clear()
    orderedChildren.clear()
  }

  fun close() {
    target.removeOnAttachStateChangeListener(this)
    if (target.isAttachedToWindow) onViewDetachedFromWindow(target)
  }

  override fun onPreDraw(): Boolean {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && target.isHardwareAccelerated &&
        effect != null && target.isShown && target.getGlobalVisibleRect(visible)) {
      recordBackdrop()
    }
    return true
  }

  fun draw(canvas: Canvas) {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && canvas.isHardwareAccelerated && effect != null) {
      backdropNode?.let { canvas.drawRenderNode(it) }
    }
  }

  @androidx.annotation.RequiresApi(Build.VERSION_CODES.S)
  private fun recordBackdrop() {
    if (backdropPath.size < 2) return
    val width = target.width
    val height = target.height
    val node = backdropNode ?: RenderNode("OneNativeBlurBackdrop").also {
      it.setRenderEffect(effect)
      backdropNode = it
    }
    node.setPosition(0, 0, width, height)
    val recording = node.beginRecording()
    try {
      targetMatrix.reset()
      for (depth in backdropPath.lastIndex downTo 1) {
        val group = backdropPath[depth]
        val branch = backdropPath[depth - 1]
        targetMatrix.preTranslate((branch.left - group.scrollX).toFloat(),
          (branch.top - group.scrollY).toFloat())
        branch.animationMatrix?.let { targetMatrix.preConcat(it) }
        targetMatrix.preConcat(branch.matrix)
      }
      if (!targetMatrix.invert(inverseTargetMatrix)) return
      recording.concat(inverseTargetMatrix)
      for (depth in backdropPath.lastIndex downTo 1) {
        val group = backdropPath[depth] as ViewGroup
        val branch = backdropPath[depth - 1]
        group.background?.apply {
          setBounds(0, 0, group.width, group.height)
          draw(recording)
        }
        if (group.clipChildren) {
          recording.clipRect(0, 0, group.width, group.height)
        }
        if (group.clipToPadding) {
          recording.clipRect(group.paddingLeft, group.paddingTop,
            group.width - group.paddingRight, group.height - group.paddingBottom)
        }
        orderedChildren.clear()
        for (position in 0 until group.childCount) {
          orderedChildren.add(group.getChildAt(group.getChildDrawingOrder(position)))
        }
        orderedChildren.sortWith(Z_ORDER)
        recording.translate(-group.scrollX.toFloat(), -group.scrollY.toFloat())
        for (child in orderedChildren) {
          if (child === branch) break
          if (child.visibility != View.VISIBLE || child.alpha <= 0f) continue
          if (group is OneNativeBackdropGroup) {
            group.recordChild(recording, child)
            continue
          }
          val saved = recording.save()
          recording.translate(child.left.toFloat(), child.top.toFloat())
          child.animationMatrix?.let { recording.concat(it) }
          recording.concat(child.matrix)
          if (child.clipToOutline) recording.clipRect(0, 0, child.width, child.height)
          if (child.alpha < 1f) {
            recording.saveLayerAlpha(0f, 0f, child.width.toFloat(), child.height.toFloat(),
              (child.alpha * 255).toInt())
          }
          recording.translate(-child.scrollX.toFloat(), -child.scrollY.toFloat())
          child.draw(recording)
          recording.restoreToCount(saved)
        }
        recording.translate(branch.left.toFloat(), branch.top.toFloat())
        branch.animationMatrix?.let { recording.concat(it) }
        recording.concat(branch.matrix)
      }
    } finally {
      node.endRecording()
    }
  }

  private companion object {
    private val Z_ORDER = Comparator<View> { left, right -> left.z.compareTo(right.z) }
  }
}

class OneNativeBlurView(context: Context) : FrameLayout(context) {

  private val backdrop = OneNativeBackdrop(this)

  var tint: String = "default"
    set(value) {
      field = value
      invalidate()
    }

  var intensity: Double = 0.5
    set(value) {
      field = value
      updateRadius()
      invalidate()
    }

  init {
    setWillNotDraw(false)
    updateRadius()
  }

  private fun updateRadius() {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      val radius = intensity.toFloat().coerceIn(0f, 1f) * MAX_RADIUS_DP * resources.displayMetrics.density
      backdrop.effect = if (radius > 0) RenderEffect.createBlurEffect(radius, radius, Shader.TileMode.CLAMP) else null
    }
  }

  override fun onDraw(canvas: Canvas) {
    super.onDraw(canvas)
    val clamped = intensity.toFloat().coerceIn(0f, 1f)
    if (clamped <= 0f || width <= 0 || height <= 0) return
    backdrop.draw(canvas)
    canvas.drawColor(scrimForTint(tint, clamped))
  }

  private companion object {
    // backdrop radius at full intensity.
    private const val MAX_RADIUS_DP = 25f

    // Base gray + alpha factor per tint family (expo-blur behavior).
    // Alpha = 255 × intensity × factor; unknown tints take the default white.
    private fun scrimForTint(tint: String, intensity: Float): Int {
      val (gray, factor) = when (tint) {
        "dark", "systemMaterialDark" -> Triple(25, 25, 25) to 0.69f
        "extraLight", "light",
        "systemMaterialLight", "systemUltraThinMaterialLight",
        "systemThickMaterialLight" -> Triple(249, 249, 249) to 0.78f
        "regular" -> Triple(179, 179, 179) to 0.82f
        "systemThinMaterialLight" -> Triple(199, 199, 199) to 0.78f
        "systemThinMaterial" -> Triple(199, 199, 199) to 0.97f
        "systemChromeMaterial" -> Triple(255, 255, 255) to 0.75f
        "systemChromeMaterialLight" -> Triple(255, 255, 255) to 0.97f
        "systemUltraThinMaterial" -> Triple(191, 191, 191) to 0.44f
        "systemThickMaterial" -> Triple(153, 153, 153) to 0.97f
        "systemThickMaterialDark" -> Triple(37, 37, 37) to 0.9f
        "systemThinMaterialDark" -> Triple(37, 37, 37) to 0.7f
        "systemUltraThinMaterialDark" -> Triple(37, 37, 37) to 0.55f
        "systemChromeMaterialDark" -> Triple(0, 0, 0) to 0.75f
        else -> Triple(255, 255, 255) to 0.44f
      }
      val alpha = (255 * intensity * factor).toInt().coerceIn(0, 255)
      return (alpha shl 24) + (gray.first shl 16) + (gray.second shl 8) + gray.third
    }
  }
}
