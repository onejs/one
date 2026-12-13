// Derived from One Android Compose, BSD-3-Clause.
package dev.peach.core

import android.content.Context
import android.view.ViewGroup
import android.widget.FrameLayout
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.platform.ViewCompositionStrategy
import androidx.compose.ui.unit.constrainHeight
import androidx.compose.ui.unit.constrainWidth
import dev.onejs.one.OneNativeSourceKeyedState
import dev.onejs.one.OneNativeSourceViewDispatch
import java.util.concurrent.ConcurrentHashMap
import java.util.function.BiConsumer
import org.json.JSONObject

private object OneKotlinSourceDispatches {
    private val instances = ConcurrentHashMap<String, OneNativeSourceViewDispatch>()

    fun get(sourceId: String): OneNativeSourceViewDispatch {
        return instances.computeIfAbsent(sourceId) { id ->
            val name = "OneNativeSourceViews_$id"
            try {
                val type = Class.forName(name)
                type.getDeclaredConstructor().newInstance() as OneNativeSourceViewDispatch
            } catch (e: ClassNotFoundException) {
                error("native view dispatch $name is not linked; rebuild the app")
            } catch (e: Exception) {
                error("failed to instantiate $name: ${e.message}")
            }
        }
    }
}

// hosts one app-authored @Composable view in the standalone PeachActivity
// host, with the same props, size and callback contract as the
// PeachOneActivity host view.
class OneKotlinSourceHostView(
    context: Context,
    private val events: BiConsumer<String, String>,
) : FrameLayout(context) {
    companion object {
        // matches RESYNC_EVENT in wireProps.native: emitted when a change
        // document cannot apply, answered by a full document
        const val RESYNC_EVENT = "\$resync"
    }

    private val keyedState = OneNativeSourceKeyedState()

    private val composeView =
        ComposeView(context).apply {
            layoutParams =
                ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT,
                )
            setViewCompositionStrategy(ViewCompositionStrategy.DisposeOnDetachedFromWindow)
        }

    private var committedSource by mutableStateOf("")
    private var committedView by mutableStateOf("")
    private var committedContractHash by mutableStateOf("")
    private var committedPropsText = "{}"
    private var resyncPending = false

    private val contentLayout = Runnable { layoutComposeContent() }

    private var reportedWidth = -1.0
    private var reportedHeight = -1.0
    private var observedWidth = -1
    private var observedHeight = -1
    private var measuringContent = false

    init {
        clipChildren = false
        addView(composeView)
        composeView.setContent {
            val source = committedSource
            val view = committedView

            if (source.isNotEmpty() && view.isNotEmpty()) {
                val dispatch = OneKotlinSourceDispatches.get(source)
                Layout(
                    content = {
                        dispatch.Content(
                            view = view,
                            state = keyedState,
                            emit = { eventName, eventArgs ->
                                onHostEvent(source, view, eventName, eventArgs)
                            },
                        )
                    },
                ) { measurables, constraints ->
                    // yoga owns the outer minimums; content keeps its natural size.
                    val contentConstraints = constraints.copy(minWidth = 0, minHeight = 0)
                    val placeables = measurables.map { it.measure(contentConstraints) }
                    val contentWidth = placeables.maxOfOrNull { it.width } ?: 0
                    val contentHeight = placeables.maxOfOrNull { it.height } ?: 0
                    if (source == committedSource && view == committedView) {
                        val changed = contentWidth != observedWidth || contentHeight != observedHeight
                        observedWidth = contentWidth
                        observedHeight = contentHeight
                        if (changed && !measuringContent && isAttachedToWindow) {
                            removeCallbacks(contentLayout)
                            post(contentLayout)
                        }
                    }
                    layout(
                        constraints.constrainWidth(contentWidth),
                        constraints.constrainHeight(contentHeight),
                    ) {
                        placeables.forEach { it.placeRelativeWithLayer(0, 0) }
                    }
                }
            }
        }
    }

    fun configure(source: String, view: String, contractHash: String, props: String) {
        val sourceOrViewChanged = source != committedSource || view != committedView
        if (sourceOrViewChanged) {
            reportedWidth = -1.0
            reportedHeight = -1.0
            observedWidth = -1
            observedHeight = -1
        }
        if (sourceOrViewChanged || contractHash != committedContractHash) {
            keyedState.reset()
        }

        if (sourceOrViewChanged || contractHash != committedContractHash || props != committedPropsText) {
            if (source.isNotEmpty() && view.isNotEmpty()) {
                val dispatch = OneKotlinSourceDispatches.get(source)
                if (dispatch.contractHash != contractHash) {
                    error(
                        "native view $source.$view changed (contract hash mismatch: expected $contractHash, got ${dispatch.contractHash}); rebuild the app"
                    )
                }
                if (!dispatch.apply(view, props, keyedState)) {
                    emitKeyedResync()
                    return
                }
            }
            committedSource = source
            committedView = view
            committedContractHash = contractHash
            committedPropsText = props
            requestLayout()
        }
    }

    fun dispose() {
        removeCallbacks(contentLayout)
        keyedState.reset()
        resyncPending = false
        reportedWidth = -1.0
        reportedHeight = -1.0
        observedWidth = -1
        observedHeight = -1
        committedSource = ""
        committedView = ""
        committedContractHash = ""
        committedPropsText = "{}"
        composeView.disposeComposition()
    }

    override fun requestLayout() {
        super.requestLayout()
        if (isAttachedToWindow) {
            removeCallbacks(contentLayout)
            post(contentLayout)
        }
    }

    private fun onHostEvent(eventSource: String, eventView: String, name: String, args: String) {
        // discard events from a detached or replaced source/view
        if (!isAttachedToWindow || eventSource != committedSource || eventView != committedView) return
        dispatchHostEvent(name, args)
    }

    // asks javascript for a full document after refusing a change document.
    // a resync asked for while detached waits for attach, since the mount
    // drops container events until the runtime attaches.
    private fun emitKeyedResync() {
        if (!dispatchHostEvent(RESYNC_EVENT, "[]")) resyncPending = true
    }

    private fun dispatchHostEvent(name: String, args: String): Boolean {
        if (!isAttachedToWindow) return false
        events.accept(
            "onHostEvent",
            JSONObject().put("name", name).put("args", args).toString(),
        )
        return true
    }

    private fun onContentSizeChanged(
        sizeSource: String,
        sizeView: String,
        widthPx: Int,
        heightPx: Int,
    ) {
        if (!isAttachedToWindow || sizeSource != committedSource || sizeView != committedView) return
        val density = resources.displayMetrics.density.toDouble()
        if (density <= 0.0) return
        val widthDp = widthPx / density
        val heightDp = heightPx / density
        if (widthDp == reportedWidth && heightDp == reportedHeight) return
        reportedWidth = widthDp
        reportedHeight = heightDp
        events.accept(
            "onHostSizeChange",
            JSONObject().put("width", widthDp).put("height", heightDp).toString(),
        )
    }

    override fun onLayout(changed: Boolean, left: Int, top: Int, right: Int, bottom: Int) {
        super.onLayout(changed, left, top, right, bottom)
        layoutComposeContent()
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        if (resyncPending && dispatchHostEvent(RESYNC_EVENT, "[]")) resyncPending = false
        post(contentLayout)
    }

    private fun layoutComposeContent() {
        if (!composeView.isAttachedToWindow || committedSource.isEmpty() || committedView.isEmpty()) return
        measuringContent = true
        try {
            // measure content before letting yoga apply the outer constraints. the
            // natural pass is bounded by the display: compose fill layouts (scaffold,
            // top app bar, nav host) take the max constraint, which is infinite when
            // unspecified and fails compose's size range check.
            val metrics = resources.displayMetrics
            val naturalHeightSpec = MeasureSpec.makeMeasureSpec(metrics.heightPixels, MeasureSpec.AT_MOST)
            measureComposeContent(
                MeasureSpec.makeMeasureSpec(metrics.widthPixels, MeasureSpec.AT_MOST),
                naturalHeightSpec,
            )
            val naturalWidth = composeView.measuredWidth
            var naturalHeight = composeView.measuredHeight
            if (width > 0 && width != naturalWidth) {
                measureComposeContent(
                    MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY),
                    naturalHeightSpec,
                )
                naturalHeight = composeView.measuredHeight
            }
            onContentSizeChanged(
                committedSource,
                committedView,
                naturalWidth,
                naturalHeight,
            )
            measureComposeContent(
                MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(height, MeasureSpec.EXACTLY),
            )
            composeView.layout(0, 0, width, height)
        } finally {
            measuringContent = false
        }
    }

    private fun measureComposeContent(widthSpec: Int, heightSpec: Int) {
        // each explicit pass must update compose constraints rather than reuse android's cache.
        composeView.forceLayout()
        for (index in 0 until composeView.childCount) {
            composeView.getChildAt(index).forceLayout()
        }
        composeView.measure(widthSpec, heightSpec)
    }

    override fun onDetachedFromWindow() {
        removeCallbacks(contentLayout)
        super.onDetachedFromWindow()
        composeView.disposeComposition()
    }
}
