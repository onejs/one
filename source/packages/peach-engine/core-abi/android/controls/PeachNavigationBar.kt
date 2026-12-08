package dev.peach.core

import android.content.Context
import android.content.res.Configuration
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.drawable.BitmapDrawable
import android.graphics.drawable.Drawable
import android.os.Build
import android.view.MotionEvent
import android.view.View
import android.widget.FrameLayout
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.size
import androidx.compose.material3.Badge
import androidx.compose.material3.BadgeDefaults
import androidx.compose.material3.BadgedBox
import androidx.compose.material3.ExperimentalMaterial3ExpressiveApi
import androidx.compose.material3.Icon
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialExpressiveTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ShortNavigationBar
import androidx.compose.material3.ShortNavigationBarDefaults
import androidx.compose.material3.ShortNavigationBarItem
import androidx.compose.material3.ShortNavigationBarItemDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.dynamicDarkColorScheme
import androidx.compose.material3.dynamicLightColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.painter.BitmapPainter
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.testTagsAsResourceId
import androidx.compose.ui.unit.dp

// material 3 expressive's short navigation bar for the tab host: the host keeps the
// screens and selection, and hands this view its items, the selected id and the colors.
@OptIn(ExperimentalMaterial3ExpressiveApi::class)
internal class PeachNavigationBar(
    context: Context,
    private val takeTouch: Runnable,
    private val onPress: (Int) -> Unit,
) : FrameLayout(context) {
    class Item(
        val id: Int,
        val title: String,
        val label: String?,
        val testID: String?,
        val badge: String,
        val badgeBackground: Int?,
        val badgeText: Int?,
        val icon: Drawable?,
        val tinted: Boolean,
    )

    // null keeps material's role for that part
    class Colors(
        val container: Int?,
        val indicator: Int?,
        val selectedIcon: Int?,
        val icon: Int?,
        val selectedText: Int?,
        val text: Int?,
    )

    private var items by mutableStateOf(emptyList<Item>())
    private var selectedId by mutableIntStateOf(View.NO_ID)
    private var colors by mutableStateOf(Colors(null, null, null, null, null, null))
    private var iconSize by mutableStateOf(0.0)
    // 1 labels only the selected item, 3 none, otherwise every item
    private var labels by mutableIntStateOf(0)
    private var dark by mutableStateOf(isDark(context.resources.configuration))

    init {
        addView(
            ComposeView(context).apply { setContent { Bar() } },
            LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT),
        )
    }

    fun setItems(next: List<Item>, selected: Int) {
        items = next
        selectedId = selected
    }

    fun setAppearance(next: Colors, size: Double, visibility: Int) {
        colors = next
        iconSize = size
        labels = visibility
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        val handled = super.dispatchTouchEvent(event)
        if (handled) takeTouch.run()
        return handled
    }

    // the activity handles uiMode in place
    override fun onConfigurationChanged(configuration: Configuration) {
        super.onConfigurationChanged(configuration)
        dark = isDark(configuration)
    }

    @Composable
    private fun Bar() {
        val context = LocalContext.current
        val scheme = remember(dark) {
            when {
                Build.VERSION.SDK_INT >= Build.VERSION_CODES.S ->
                    if (dark) dynamicDarkColorScheme(context) else dynamicLightColorScheme(context)
                dark -> darkColorScheme()
                else -> lightColorScheme()
            }
        }
        MaterialExpressiveTheme(colorScheme = scheme) {
            val palette = colors
            val itemColors = ShortNavigationBarItemDefaults.colors().copy(
                selectedIconColor = palette.selectedIcon.color(),
                selectedTextColor = palette.selectedText.color(),
                selectedIndicatorColor = palette.indicator.color(),
                unselectedIconColor = palette.icon.color(),
                unselectedTextColor = palette.text.color(),
            )
            // the bar sizes items by clamping into its minimum width, so an exact-width host
            // would stretch every item to the full width; a box hands it loose constraints
            Box {
                ShortNavigationBar(
                    modifier = Modifier.semantics { testTagsAsResourceId = true },
                    containerColor = palette.container?.let { Color(it) } ?: ShortNavigationBarDefaults.containerColor,
                ) {
                    for (item in items) {
                        val selected = item.id == selectedId
                        val showLabel = when (labels) {
                            1 -> selected
                            3 -> false
                            else -> true
                        }
                        var modifier: Modifier = Modifier
                        if (!item.testID.isNullOrEmpty()) modifier = modifier.testTag(item.testID)
                        if (!item.label.isNullOrEmpty()) modifier = modifier.semantics { contentDescription = item.label }
                        ShortNavigationBarItem(
                            selected = selected,
                            onClick = { onPress(item.id) },
                            icon = { ItemIcon(item) },
                            label = if (showLabel) ({ Text(item.title) }) else null,
                            modifier = modifier,
                            colors = itemColors,
                        )
                    }
                }
            }
        }
    }

    @Composable
    private fun ItemIcon(item: Item) {
        BadgedBox(badge = {
            if (item.badge.isNotEmpty()) {
                Badge(
                    containerColor = item.badgeBackground?.let { Color(it) } ?: BadgeDefaults.containerColor,
                    contentColor = item.badgeText?.let { Color(it) } ?: MaterialTheme.colorScheme.onError,
                ) { Text(item.badge) }
            }
        }) {
            val size = Modifier.size(if (iconSize > 0) iconSize.dp else 24.dp)
            val drawable = item.icon
            if (drawable == null) {
                // an icon that has not rastered yet keeps its place
                Spacer(size)
            } else {
                val painter = remember(drawable) { BitmapPainter(bitmap(drawable).asImageBitmap()) }
                Icon(
                    painter = painter,
                    contentDescription = null,
                    tint = if (item.tinted) LocalContentColor.current else Color.Unspecified,
                    modifier = size,
                )
            }
        }
    }

    private companion object {
        fun isDark(configuration: Configuration) =
            configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES

        fun Int?.color() = this?.let { Color(it) } ?: Color.Unspecified

        fun bitmap(drawable: Drawable): Bitmap {
            if (drawable is BitmapDrawable && drawable.bitmap != null) return drawable.bitmap
            val bitmap = Bitmap.createBitmap(
                drawable.intrinsicWidth.coerceAtLeast(1), drawable.intrinsicHeight.coerceAtLeast(1), Bitmap.Config.ARGB_8888)
            val canvas = Canvas(bitmap)
            drawable.setBounds(0, 0, canvas.width, canvas.height)
            drawable.draw(canvas)
            return bitmap
        }
    }
}
