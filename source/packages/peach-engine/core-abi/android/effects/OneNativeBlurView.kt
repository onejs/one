package dev.onejs.onenative

import android.content.Context
import android.graphics.Canvas
import android.graphics.Matrix
import android.graphics.Rect
import android.graphics.RenderEffect
import android.graphics.RenderNode
import android.graphics.Shader
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.Drawable
import android.os.Build
import android.view.View
import android.view.ViewGroup
import android.view.ViewTreeObserver
import android.widget.FrameLayout
import kotlin.math.ceil

// drawChild reuses the child's display list, including its scroll, outline and render effects.
internal open class OneNativeBackdropGroup(context: Context) : FrameLayout(context) {
  // whether this group draws itself at an opacity of 0, which its alpha does not tell
  @JvmField var fadedAway = false
  // counts what this group itself was told to draw anew, as its background. what is told of a child counts only where the group
  // calls invalidate() for it, as a mask does, which draws its first child itself
  var ownDrawings = 0
    private set

  fun recordChild(canvas: Canvas, child: View) {
    drawChild(canvas, child, drawingTime)
  }

  override fun invalidate() {
    ownDrawings++
    super.invalidate()
  }

  override fun invalidateDrawable(drawable: Drawable) {
    if (verifyDrawable(drawable)) ownDrawings++
    super.invalidateDrawable(drawable)
  }
}

// what a box does to all that is behind it. two that are equal do the same, so a box given the second keeps its blur
internal abstract class OneNativeBackdropEffect(
  // the sigma of the gaussian that leaves as much detail as the effect does, 0 where it leaves all of it
  val softness: Float,
) {
  // the effect on a backdrop that is drawn at this share of the box's size
  abstract fun at(share: Float): RenderEffect

  companion object {
    // hwui maps a blur's radius to a sigma of 0.57735 * radius + 0.5
    fun blurSigma(radius: Float): Float = 0.57735f * radius + 0.5f

    @JvmStatic fun blurRadius(sigma: Float): Float = (sigma - 0.5f) / 0.57735f
  }
}

// records only the content below the target, in its local coordinate system. a view below is recorded by its own render
// node, whose changes reach the blur by themselves, so a recording stands until something it copied changes
internal class OneNativeBackdrop(private val target: View) :
  View.OnAttachStateChangeListener, ViewTreeObserver.OnPreDrawListener {
  var effect: OneNativeBackdropEffect? = null
    set(value) {
      if (field == value) return
      field = value
      effectShare = 0f
      // the target draws the node from its first frame on, so a picture that comes later needs no new drawing of the target
      if (value != null && pictureNode == null) pictureNode = RenderNode("OneNativeBlurPicture")
      target.invalidate()
    }
  private val visible = Rect()
  private val backdropPath = ArrayList<View>()
  private val orderedChildren = ArrayList<View>()
  private val targetMatrix = Matrix()
  private val inverseTargetMatrix = Matrix()
  // what is behind the target, as large as on the page. skia keeps a text for the size it was drawn at, so the two share it
  private var sourceNode: RenderNode? = null
  // the source with the effect on it, which android makes of a layer of the node's own size
  private var backdropNode: RenderNode? = null
  // the share of the target's size the backdrop's effect was made for, 0 where the target has another by now
  private var effectShare = 0f
  // draws the backdrop, and as a layer keeps the blur
  private var pictureNode: RenderNode? = null
  // what the last recording copied: numbers, and the views below the target with the backgrounds of the groups it stands in
  private var copiedNumbers = IntArray(128)
  private var numbers = 0
  private val copiedParts = ArrayList<Any?>()
  private var parts = 0
  private var changed = false
  private val matrixValues = FloatArray(9)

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
    discard()
    backdropPath.clear()
  }

  fun close() {
    target.removeOnAttachStateChangeListener(this)
    if (target.isAttachedToWindow) onViewDetachedFromWindow(target)
  }

  override fun onPreDraw(): Boolean {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && target.isHardwareAccelerated) {
      if (showsBlur() && target.getGlobalVisibleRect(visible)) prepareBackdrop() else discard()
    }
    return true
  }

  private fun showsBlur(): Boolean {
    if (effect == null || !target.isShown) return false
    for (view in backdropPath) if (view.alpha <= 0f || view is OneNativeBackdropGroup && view.fadedAway) return false
    return true
  }

  // a node with nothing to draw gives its layer back
  private fun discard() {
    if (sourceNode?.hasDisplayList() == true) sourceNode?.discardDisplayList()
    if (backdropNode?.hasDisplayList() == true) backdropNode?.discardDisplayList()
    if (pictureNode?.hasDisplayList() == true) pictureNode?.discardDisplayList()
    orderedChildren.clear()
    forgetCopied()
  }

  // holds nothing of the last recording, so the next frame records anew
  private fun forgetCopied() {
    copiedParts.clear()
    numbers = 0
    parts = 0
  }

  @androidx.annotation.RequiresApi(Build.VERSION_CODES.S)
  private fun prepareBackdrop() {
    val effect = effect ?: return
    if (backdropPath.size < 2) return
    val soft = effect.softness >= LAYER_SOFTNESS && !dwarfsWindow()
    val share = if (soft) LARGEST_SHARE else 1f
    if (copyChanged()) recordSource()
    arrangeBackdrop(share)
    if (effectShare != share) {
      backdropNode?.setRenderEffect(effect.at(share))
      effectShare = share
    }
    arrangePicture(if (soft) pictureShare(effect.softness) else 1f)
  }

  // halved for as long as it leaves the blur its sigma
  private fun pictureShare(softness: Float): Float {
    var share = LARGEST_SHARE
    while (softness * share >= 2 * LAYER_SOFTNESS) share /= 2
    return share
  }

  // a layer of all of such a target, as of a long one in a scroller, would mostly hold what nobody sees
  private fun dwarfsWindow(): Boolean {
    val window = backdropPath[backdropPath.lastIndex]
    return target.width.toLong() * target.height > 2L * window.width * window.height
  }

  // a smaller backdrop is drawn from a layer of the source, each of its pixels the average of four
  @androidx.annotation.RequiresApi(Build.VERSION_CODES.S)
  private fun arrangeBackdrop(share: Float) {
    val source = sourceNode ?: return
    val backdrop = backdropNode ?: RenderNode("OneNativeBlurBackdrop").also { backdropNode = it }
    drawAt(share, backdrop, source)
    source.setRenderEffect(if (share < 1f) UNCHANGED else null)
  }

  // the picture draws the backdrop, and as a layer at the size its blur leaves to see
  @androidx.annotation.RequiresApi(Build.VERSION_CODES.S)
  private fun arrangePicture(share: Float) {
    val backdrop = backdropNode ?: return
    val picture = pictureNode ?: return
    drawAt(share, picture, backdrop)
    picture.setRenderEffect(if (share < 1f) UNCHANGED else null)
  }

  // has a node of this share of the target's size draw another one, both shown as large as the target
  @androidx.annotation.RequiresApi(Build.VERSION_CODES.S)
  private fun drawAt(share: Float, node: RenderNode, drawn: RenderNode) {
    if (target.width == 0 || target.height == 0) return
    val width = ceil(target.width * share).toInt()
    val height = ceil(target.height * share).toInt()
    val across = target.width / width.toFloat()
    val down = target.height / height.toFloat()
    val resized = node.setPosition(0, 0, width, height)
    if (!resized && node.scaleX == across && node.scaleY == down && node.hasDisplayList()) return
    node.setPivotX(0f)
    node.setPivotY(0f)
    node.setScaleX(across)
    node.setScaleY(down)
    val recording = node.beginRecording()
    if (share < 1f) recording.scale(1 / across, 1 / down)
    recording.drawRenderNode(drawn)
    node.endRecording()
  }

  // whether anything a recording copies is other than in the last one
  private fun copyChanged(): Boolean {
    changed = sourceNode?.hasDisplayList() != true
    val lastNumbers = numbers
    val lastParts = parts
    numbers = 0
    parts = 0
    if (!copyPath()) {
      forgetCopied()
      return true
    }
    for (index in copiedParts.lastIndex downTo parts) copiedParts.removeAt(index)
    return changed || numbers != lastNumbers || parts != lastParts
  }

  // false at the first view or background whose drawing a recording copies and that doesn't tell when it changes
  private fun copyPath(): Boolean {
    copy(target.width)
    copy(target.height)
    for (depth in backdropPath.lastIndex downTo 1) {
      val group = backdropPath[depth] as ViewGroup
      val branch = backdropPath[depth - 1]
      copy(branch.left)
      copy(branch.top)
      copy(branch.matrix)
      copy(branch.animationMatrix)
      if (!copyGroup(group)) return false
      for (child in orderedChildrenBelow(group, branch)) if (!copyBelow(group, child)) return false
    }
    return true
  }

  // a group's background, and how it lays and cuts what is in it
  private fun copyGroup(group: ViewGroup): Boolean {
    copy(group.width)
    copy(group.height)
    copy(group.scrollX)
    copy(group.scrollY)
    copy(if (group.clipChildren) 1 else 0)
    copy(if (group.clipToPadding) 1 else 0)
    copy(group.paddingLeft)
    copy(group.paddingTop)
    copy(group.paddingRight)
    copy(group.paddingBottom)
    val background = group.background
    copy(background)
    when {
      background == null -> {}
      group is OneNativeBackdropGroup -> copy(group.ownDrawings)
      background is ColorDrawable -> {
        copy(background.color)
        copy(background.alpha)
      }
      else -> return false
    }
    return true
  }

  private fun copyBelow(group: ViewGroup, view: View): Boolean {
    copyBounds(view)
    if (group is OneNativeBackdropGroup) return true
    // a view of another group is drawn into the recording itself, and what is in it by render nodes, which android leaves as
    // they were while the view has a software layer
    if (view !is OneNativeBackdropGroup || view.layerType == View.LAYER_TYPE_SOFTWARE || !copyGroup(view)) return false
    copy(view.matrix)
    copy(view.animationMatrix)
    copy(view.alpha.toRawBits())
    copy(view.ownDrawings)
    copy(if (view.clipToOutline) 1 else 0)
    for (position in 0 until view.childCount) {
      val child = view.getChildAt(view.getChildDrawingOrder(position))
      copy(child.visibility)
      copy(child.z.toRawBits())
      copyBounds(child)
    }
    return true
  }

  // a view that its render node draws moves and fades by that node. but android leaves it out of a recording its bounds lie
  // outside of, unless it has a transform
  private fun copyBounds(view: View) {
    copy(view)
    copy(view.left)
    copy(view.top)
    copy(view.right)
    copy(view.bottom)
    copy(if (view.matrix.isIdentity) 1 else 0)
  }

  private fun copy(number: Int) {
    if (numbers == copiedNumbers.size) copiedNumbers = copiedNumbers.copyOf(numbers * 2)
    if (copiedNumbers[numbers] != number) {
      copiedNumbers[numbers] = number
      changed = true
    }
    numbers++
  }

  private fun copy(matrix: Matrix?) {
    if (matrix == null || matrix.isIdentity) return copy(0)
    matrix.getValues(matrixValues)
    for (value in matrixValues) copy(value.toRawBits())
  }

  private fun copy(part: Any?) {
    if (parts == copiedParts.size) copiedParts.add(null)
    if (copiedParts[parts] !== part) {
      copiedParts[parts] = part
      changed = true
    }
    parts++
  }

  // the children of a group that show below one of them, in the order they are drawn
  private fun orderedChildrenBelow(group: ViewGroup, branch: View): List<View> {
    orderedChildren.clear()
    for (position in 0 until group.childCount) {
      orderedChildren.add(group.getChildAt(group.getChildDrawingOrder(position)))
    }
    orderedChildren.sortWith(Z_ORDER)
    var below = 0
    for (index in orderedChildren.indices) {
      val child = orderedChildren[index]
      if (child === branch) break
      if (child.visibility == View.VISIBLE && child.alpha > 0f) orderedChildren[below++] = child
    }
    while (orderedChildren.size > below) orderedChildren.removeAt(orderedChildren.lastIndex)
    return orderedChildren
  }

  fun draw(canvas: Canvas) {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && canvas.isHardwareAccelerated && effect != null) {
      pictureNode?.let(canvas::drawRenderNode)
    }
  }

  @androidx.annotation.RequiresApi(Build.VERSION_CODES.S)
  private fun recordSource() {
    val node = sourceNode ?: RenderNode("OneNativeBlurSource").also { sourceNode = it }
    node.setPosition(0, 0, target.width, target.height)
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
        recording.translate(-group.scrollX.toFloat(), -group.scrollY.toFloat())
        for (child in orderedChildrenBelow(group, branch)) {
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
    // makes a node a layer and changes nothing of it. android holds the image of a layer that has no effect, so skia would give
    // the layer another texture each time it is drawn again
    @get:androidx.annotation.RequiresApi(Build.VERSION_CODES.S)
    private val UNCHANGED by lazy { RenderEffect.createOffsetEffect(0f, 0f) }
    // the sigma from which a blur is drawn by layers. at half the size half of it is left, and with less the smaller size shows
    private const val LAYER_SOFTNESS = 16f
    // each pixel of what is drawn at this share is the average of four, so no thin line gets lost
    private const val LARGEST_SHARE = 0.5f
  }
}

internal class OneNativeBlurView(context: Context) : OneNativeBackdropGroup(context) {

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
      backdrop.effect = if (radius <= 0) null else Blur(OneNativeBackdropEffect.blurSigma(radius))
    }
  }

  private data class Blur(private val sigma: Float) : OneNativeBackdropEffect(sigma) {
    override fun at(share: Float): RenderEffect {
      val radius = blurRadius(sigma * share)
      return RenderEffect.createBlurEffect(radius, radius, Shader.TileMode.CLAMP)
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
