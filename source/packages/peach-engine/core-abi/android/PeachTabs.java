package dev.peach.core;

import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.Picture;
import android.graphics.Rect;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.os.CancellationSignal;
import android.view.ContextThemeWrapper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import android.widget.ScrollView;

import androidx.core.view.WindowInsetsCompat;

import com.google.android.material.color.DynamicColors;
import com.google.android.material.tabs.TabLayout;
import dev.onejs.onenative.OneNativeBackdropGroup;

import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashMap;
import java.util.function.BiConsumer;
import java.util.function.BooleanSupplier;
import java.util.function.LongFunction;

final class PeachTabs extends FrameLayout {
  static final class Inline extends FrameLayout {
    private final Runnable takeTouch;
    private final BooleanSupplier canStartTouch;
    private final BiConsumer<String, String> emit;
    private TabLayout bar;
    private Props props;
    private Item[] items = new Item[0];
    private TabLayout.Tab selected;
    private boolean applying;
    private int night;

    Inline(Context context, Runnable takeTouch, BooleanSupplier canStartTouch, BiConsumer<String, String> emit) {
      super(context);
      this.takeTouch = takeTouch;
      this.canStartTouch = canStartTouch;
      this.emit = emit;
      night = nightMode(context.getResources().getConfiguration());
      bar = createBar();
    }

    // a tab layout resolves its colors when built, so a night mode change builds it again
    @Override protected void onConfigurationChanged(Configuration configuration) {
      super.onConfigurationChanged(configuration);
      int next = nightMode(configuration);
      if (next == night) return;
      night = next;
      removeView(bar);
      bar = createBar();
      items = new Item[0];
      if (props != null) apply(props);
    }

    private TabLayout createBar() {
      TabLayout created = new TabLayout(materialContext(getContext())) {
        @Override public boolean dispatchTouchEvent(MotionEvent event) {
          if (event.getActionMasked() == MotionEvent.ACTION_DOWN && !canStartTouch.getAsBoolean()) return false;
          boolean handled = super.dispatchTouchEvent(event);
          if (handled) takeTouch.run();
          return handled;
        }
      };
      created.setTabMode(TabLayout.MODE_AUTO);
      addView(created, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
      created.addOnTabSelectedListener(new TabLayout.OnTabSelectedListener() {
        @Override public void onTabSelected(TabLayout.Tab tab) {
          if (applying) return;
          if (tab.view.isEnabled())
            emit.accept("selected", "{\"value\":" + JSONObject.quote((String) tab.getTag()) + "}");
          post(() -> {
            if (bar.getSelectedTabPosition() == tab.getPosition() && selected != tab)
              select(selected);
          });
        }
        @Override public void onTabUnselected(TabLayout.Tab tab) {}
        @Override public void onTabReselected(TabLayout.Tab tab) {}
      });
      return created;
    }

    private static boolean sameItems(Item[] before, Item[] next) {
      if (before.length != next.length) return false;
      for (int index = 0; index < before.length; index++)
        if (!before[index].same(next[index])) return false;
      return true;
    }

    void apply(Props props) {
      this.props = props;
      if (!sameItems(items, props.items)) {
        items = props.items;
        applying = true;
        bar.removeAllTabs();
        for (Item item : items) {
          TabLayout.Tab tab = bar.newTab().setText(item.title).setTag(item.value);
          bar.addTab(tab, false);
          tab.view.setEnabled(!item.disabled);
        }
        applying = false;
      }
      String value = props.value;
      TabLayout.Tab match = null;
      for (int index = 0; value != null && index < bar.getTabCount(); index++) {
        TabLayout.Tab tab = bar.getTabAt(index);
        if (tab != null && value.equals(tab.getTag())) {
          match = tab;
          break;
        }
      }
      selected = match;
      select(match);
    }

    private void select(TabLayout.Tab tab) {
      applying = true;
      bar.selectTab(tab);
      applying = false;
    }
  }

  static final class Props {
    final Item[] items;
    final String value;
    final boolean rejectStale, hidden, respectsIME;
    final Integer background;
    final String selection;
    final int baseProvenance;
    final ScreenSpec[] screens;

    Props(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      if (record.flag()) {
        value = record.string();
        items = new Item[record.count()];
        for (int index = 0; index < items.length; index++) items[index] = new Item(record);
        rejectStale = hidden = respectsIME = false;
        background = null;
        selection = null;
        baseProvenance = 0;
        screens = null;
      } else {
        items = null;
        value = null;
        rejectStale = record.flag();
        hidden = record.flag();
        respectsIME = record.flag();
        background = record.color();
        selection = record.string("");
        baseProvenance = (int) record.number();
        screens = new ScreenSpec[record.count()];
        for (int index = 0; index < screens.length; index++) screens[index] = new ScreenSpec(record);
      }
    }
  }

  private static final class Item {
    final String title, value;
    final boolean disabled;

    Item(PeachContainerRecord record) {
      title = record.string("");
      value = record.string("");
      disabled = record.flag();
    }

    boolean same(Item other) {
      return title.equals(other.title) && value.equals(other.value) && disabled == other.disabled;
    }
  }

  private static final class ScreenSpec {
    final long node, iconNode, selectedIconNode;
    final String key, title, badge, label, testID, icon, image, selectedIcon, selectedImage,
        iconTinting, selectedIconTinting;
    final boolean prevent, scrollToTop;
    final Appearance appearance;

    ScreenSpec(PeachContainerRecord record) {
      node = (long) record.number();
      key = record.string("");
      title = record.string("");
      prevent = record.flag();
      badge = record.string("");
      label = record.string("");
      testID = record.string();
      icon = record.string("");
      image = record.string("");
      selectedIcon = record.string();
      selectedImage = record.string();
      iconTinting = record.string("");
      selectedIconTinting = record.string(iconTinting);
      scrollToTop = record.flag();
      iconNode = (long) record.number();
      selectedIconNode = (long) record.number();
      appearance = new Appearance(record);
    }
  }

  private static final class Appearance {
    final Integer background, ripple, indicator, badgeBackground, badgeText;
    final boolean indicatorEnabled;
    final double iconSize;
    final int visibility;
    final String fontFamily;
    final int fontWeight;
    final double labelSize, selectedLabelSize;
    final boolean italic;
    final Integer[] text = new Integer[4], icons = new Integer[4];

    Appearance(PeachContainerRecord record) {
      background = record.color();
      ripple = record.color();
      indicator = record.color();
      badgeBackground = record.color();
      badgeText = record.color();
      indicatorEnabled = record.flag();
      iconSize = record.number();
      visibility = (int) record.number();
      fontFamily = record.string();
      labelSize = record.number();
      selectedLabelSize = record.number();
      fontWeight = (int) record.number();
      italic = record.flag();
      for (int index = 0; index < text.length; index++) {
        text[index] = record.color();
        icons[index] = record.color();
      }
    }
  }

  private static final class TabItem {
    final int id = View.generateViewId();
    String iconKey;
    Drawable icon;
    CancellationSignal request;

    boolean changeIcon(String key) {
      if (key != null && key.equals(iconKey)) return false;
      if (request != null) request.cancel();
      request = null;
      icon = null;
      iconKey = key;
      return true;
    }
  }

  private static final class Screen {
    final long node;
    final String key;
    final TabItem item;
    final View view;
    final ScreenSpec props;

    Screen(TabItem item, View view, ScreenSpec props) {
      this.node = props.node;
      this.key = props.key;
      this.item = item;
      this.view = view;
      this.props = props;
    }
  }

  private final PeachNavigationBar bar;
  private final PeachImageLoader images;
  private final BiConsumer<String, String> emit;
  private final LongFunction<View> mountedView;
  private final PeachText.TypefaceResolver typefaces;
  private final HashMap<Long, TabItem> itemsByNode = new HashMap<>();
  // each item's icon view, which the item draws again when its content changes
  private final HashMap<View, TabItem> iconViews = new HashMap<>();
  private boolean iconRedrawPosted;
  private final ArrayList<Screen> screens = new ArrayList<>();
  private Props props;
  private String appliedSelection;
  private int appliedProvenance;
  private Screen selected;
  private int provenance = -1;
  private int lastUserProvenance = -1;
  private int background;
  private boolean imeCoversBar;
  private int barHeight;

  final OneNativeBackdropGroup content;

  PeachTabs(Context context, Runnable takeTouch, PeachImageLoader images,
      LongFunction<View> mountedView, PeachText.TypefaceResolver typefaces, BiConsumer<String, String> emit) {
    super(context);
    this.typefaces = typefaces;
    content = new OneNativeBackdropGroup(context);
    addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
    this.images = images;
    this.emit = emit;
    this.mountedView = mountedView;
    bar = new PeachNavigationBar(context, takeTouch, id -> {
      pressed(id);
      return kotlin.Unit.INSTANCE;
    });
    addView(bar, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT, Gravity.BOTTOM));
    // screens end at the bar's top, as material and react-native-screens lay out tab content
    bar.addOnLayoutChangeListener((view, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) ->
        reportBarHeight());
  }

  // material components take the wallpaper's colors where the device offers dynamic color
  static Context materialContext(Context context) {
    return DynamicColors.wrapContextIfAvailable(new ContextThemeWrapper(context,
        com.google.android.material.R.style.Theme_Material3_DayNight_NoActionBar));
  }

  static int nightMode(Configuration configuration) {
    return configuration.uiMode & Configuration.UI_MODE_NIGHT_MASK;
  }

  @Override public WindowInsets onApplyWindowInsets(WindowInsets insets) {
    imeCoversBar = WindowInsetsCompat.toWindowInsetsCompat(insets, this)
        .getInsets(WindowInsetsCompat.Type.ime()).bottom > 0;
    updateBarVisibility();
    return super.onApplyWindowInsets(insets);
  }

  private void updateBarVisibility() {
    // the host already resizes above the ime; a bar that ignores it stays covered.
    bar.setVisibility(props != null && (props.hidden || imeCoversBar && !props.respectsIME)
        ? GONE : VISIBLE);
    reportBarHeight();
  }

  private void reportBarHeight() {
    int height = bar.getVisibility() == VISIBLE ? bar.getHeight() : 0;
    if (height == barHeight) return;
    barHeight = height;
    emit("barLayout", "height", (double) height / getResources().getDisplayMetrics().density);
  }

  @Override public void setBackgroundColor(int color) {
    background = color;
    super.setBackgroundColor(props != null && props.background != null ? props.background : color);
  }

  void apply(Props next) {
    props = next;
    setBackgroundColor(background);
    updateBarVisibility();
    Screen previous = selected;
    screens.clear();
    for (ScreenSpec screen : next.screens) {
      View view = mountedView.apply(screen.node);
      if (view != null && view.getParent() == content) {
        TabItem item = itemsByNode.computeIfAbsent(screen.node, ignored -> new TabItem());
        screens.add(new Screen(item, view, screen));
      }
    }
    screens.sort(Comparator.comparingInt(screen -> content.indexOfChild(screen.view)));
    itemsByNode.values().removeIf(item -> {
      for (Screen screen : screens) if (screen.item == item) return false;
      item.changeIcon(null);
      return true;
    });
    selected = previous == null ? null : screen(previous.key);
    if (screens.isEmpty()) {
      updateItems();
      return;
    }
    String selection = next.selection;
    int baseProvenance = next.baseProvenance;
    Screen requested = screen(selection);
    if (requested != null && (!selection.equals(appliedSelection) || baseProvenance != appliedProvenance)) {
      appliedSelection = selection;
      appliedProvenance = baseProvenance;
      if (selected != null && next.rejectStale
          && lastUserProvenance >= 0 && baseProvenance < lastUserProvenance) {
        emit("tabSelectionRejected", "rejectedScreenKey", selection, "rejectedBaseProvenance", baseProvenance,
            "rejectionReason", "stale");
      } else if (selected == requested) {
        emit("tabSelectionRejected", "rejectedScreenKey", selection, "rejectedBaseProvenance", baseProvenance,
            "rejectionReason", "repeated");
      } else {
        select(requested, "programmatic-js");
      }
    }
    if (selected == null && requested != null) select(requested, "implicit");
    for (Screen screen : screens) screen.view.setVisibility(screen == selected ? VISIBLE : INVISIBLE);
    updateBar();
  }

  private Screen screen(String key) {
    for (Screen screen : screens) if (screen.key.equals(key)) return screen;
    return null;
  }

  private void pressed(int id) {
    for (Screen screen : screens) {
      if (screen.item.id != id) continue;
      if (screen != selected && screen.props.prevent) {
        emit("tabSelectionPrevented", "preventedScreenKey", screen.key);
        return;
      }
      select(screen, "user");
      updateAppearance();
      updateItems();
      return;
    }
  }

  private void select(Screen next, String origin) {
    boolean repeated = selected == next;
    boolean scrolled = repeated && next.props.scrollToTop && scrollToTop(next.view);
    if (!repeated) {
      Screen previous = selected;
      if (previous != null) lifecycle("willDisappear", previous);
      lifecycle("willAppear", next);
      if (previous != null) previous.view.setVisibility(INVISIBLE);
      next.view.setVisibility(VISIBLE);
      selected = next;
      if (previous != null) lifecycle("didDisappear", previous);
      lifecycle("didAppear", next);
    }
    provenance++;
    if (origin.equals("user")) lastUserProvenance = provenance;
    emit("tabSelected", "isRepeated", repeated, "hasTriggeredSpecialEffect", scrolled, "actionOrigin", origin);
  }

  // false where there is nothing to scroll, or its top shows already
  private static boolean scrollToTop(View screen) {
    ScrollView scroll = shownScrollView(screen, true);
    if (scroll == null) scroll = shownScrollView(screen, false);
    if (scroll == null || scroll.getScrollY() <= 0) return false;
    scroll.smoothScrollTo(scroll.getScrollX(), 0);
    return true;
  }

  // the one that shows most of those its screen marked, or else of those with something to scroll, and the
  // outermost of equals: a row that scrolls sideways is a ScrollView too, and a pager keeps the pages beside the
  // shown one attached, where rounding can leave an edge of one on the screen
  private static ScrollView shownScrollView(View screen, boolean marked) {
    ArrayDeque<View> views = new ArrayDeque<>();
    views.add(screen);
    ScrollView most = null;
    long area = 0;
    Rect rect = new Rect();
    while (!views.isEmpty()) {
      View view = views.remove();
      // tabs inside the screen scroll their own
      if (view.getVisibility() != VISIBLE || view instanceof PeachTabs || !(view instanceof ViewGroup)) continue;
      if (view instanceof ScrollView && view.getGlobalVisibleRect(rect) && (long) rect.width() * rect.height() > area
          && (marked ? view.getParent() instanceof PeachMount.ScrollMarker
              : view.canScrollVertically(-1) || view.canScrollVertically(1))) {
        most = (ScrollView) view;
        area = (long) rect.width() * rect.height();
      }
      ViewGroup parent = (ViewGroup) view;
      for (int index = 0; index < parent.getChildCount(); index++) views.add(parent.getChildAt(index));
    }
    return most;
  }

  private void updateBar() {
    updateAppearance();
    updateItems();
  }

  private void updateItems() {
    iconViews.clear();
    ArrayList<PeachNavigationBar.Item> items = new ArrayList<>();
    for (Screen screen : screens) {
      ScreenSpec itemProps = screen.props;
      setIcon(screen);
      String tint = screen == selected ? itemProps.selectedIconTinting : itemProps.iconTinting;
      Appearance appearance = itemProps.appearance;
      items.add(new PeachNavigationBar.Item(screen.item.id, itemProps.title, itemProps.label, itemProps.testID,
          itemProps.badge, appearance.badgeBackground, appearance.badgeText, screen.item.icon,
          !tint.equals("original")));
    }
    bar.setItems(items, selected == null ? View.NO_ID : selected.item.id);
  }

  private void setIcon(Screen screen) {
    TabItem item = screen.item;
    ScreenSpec props = screen.props;
    long node = screen == selected && props.selectedIconNode != 0 ? props.selectedIconNode : props.iconNode;
    if (node != 0) {
      View view = mountedView.apply(node);
      if (view != null) iconViews.put(view, item);
      if (!item.changeIcon("node:" + node)) return;
      if (view == null || view.getWidth() == 0 || view.getHeight() == 0) return;
      // the icon view's pixels, which the bar tints like any item icon
      Picture picture = new Picture();
      view.draw(picture.beginRecording(view.getWidth(), view.getHeight()));
      picture.endRecording();
      // a decoded image is a hardware bitmap, which only a picture can draw into a software one
      item.icon = new BitmapDrawable(getResources(), Bitmap.createBitmap(picture, view.getWidth(),
          view.getHeight(), Bitmap.Config.ARGB_8888));
      return;
    }
    String name = props.icon;
    String uri = props.image;
    if (screen == selected && (props.selectedIcon != null || props.selectedImage != null)) {
      name = props.selectedIcon == null ? "" : props.selectedIcon;
      uri = props.selectedImage == null ? "" : props.selectedImage;
    }
    if (!item.changeIcon(name + "\n" + uri)) return;
    if (!name.isEmpty()) {
      int resource = getResources().getIdentifier(name, "drawable", getContext().getPackageName());
      if (resource == 0) resource = getResources().getIdentifier(name, "drawable", "android");
      if (resource != 0) item.icon = getContext().getDrawable(resource);
    } else if (!uri.isEmpty()) {
      item.request = images.loadDrawable(uri, drawable -> {
        item.request = null;
        if (drawable == null) return;
        item.icon = drawable;
        updateItems();
      });
    }
  }

  // an icon view's content rasters after its item takes it, and changes later, so the item draws it again
  @Override public void onDescendantInvalidated(View child, View target) {
    super.onDescendantInvalidated(child, target);
    if (iconViews.isEmpty()) return;
    for (View view = target; view != null && view != this;
        view = view.getParent() instanceof View ? (View) view.getParent() : null) {
      TabItem item = iconViews.get(view);
      if (item == null) continue;
      item.iconKey = null;
      if (!iconRedrawPosted) {
        iconRedrawPosted = true;
        post(() -> {
          iconRedrawPosted = false;
          updateItems();
        });
      }
      return;
    }
  }

  private void updateAppearance() {
    Appearance appearance = selected == null ? null : selected.props.appearance;
    if (appearance == null) {
      bar.setAppearance(new PeachNavigationBar.Colors(null, null, null, null, null, null),
          new PeachNavigationBar.LabelFont(null, 0, 0), 0, 0);
      return;
    }
    // the record's states run disabled, selected, focused, enabled
    bar.setAppearance(new PeachNavigationBar.Colors(appearance.background,
        appearance.indicatorEnabled ? appearance.indicator : Integer.valueOf(0x00000000),
        appearance.icons[1], appearance.icons[3], appearance.text[1], appearance.text[3]),
        labelFont(appearance), appearance.iconSize, appearance.visibility);
  }

  private PeachNavigationBar.LabelFont labelFont(Appearance appearance) {
    // material's labels are medium
    int weight = appearance.fontWeight == 0 ? 500 : appearance.fontWeight;
    Typeface face = appearance.fontFamily == null && appearance.fontWeight == 0 && !appearance.italic
        ? null : typefaces.resolve(appearance.fontFamily, weight, appearance.italic);
    return new PeachNavigationBar.LabelFont(face, appearance.labelSize, appearance.selectedLabelSize);
  }

  private void lifecycle(String event, Screen screen) {
    JSONObject detail = new JSONObject();
    put(detail, "node", Long.toString(screen.node));
    emit.accept(event, detail.toString());
  }

  private void emit(String event, Object... fields) {
    JSONObject detail = new JSONObject();
    put(detail, "selectedScreenKey", selected == null ? "" : selected.key);
    put(detail, "provenance", provenance);
    for (int i = 0; i < fields.length; i += 2) put(detail, (String) fields[i], fields[i + 1]);
    emit.accept(event, detail.toString());
  }

  private static void put(JSONObject json, String key, Object value) {
    try {
      json.put(key, value);
    } catch (JSONException error) {
      throw new IllegalStateException(error);
    }
  }
}
