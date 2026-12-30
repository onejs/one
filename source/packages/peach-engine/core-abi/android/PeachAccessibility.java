package dev.peach.core;

import android.graphics.Rect;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.ViewParent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeInfo.AccessibilityAction;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.RadioButton;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.ToggleButton;
import java.nio.charset.StandardCharsets;
import java.util.function.LongFunction;
import java.util.function.LongSupplier;

final class PeachAccessibility extends View.AccessibilityDelegate {
  static final int ELEMENT = 1, HIDDEN = 2, DISABLED = 4, SELECTED = 8,
      CHECKED = 16, MIXED = 32, GROUP = 256, EXCLUDED = 512, ACTIVATE = 1024;
  private static final int BUSY = 64, ADJUST = 8192, UNCHECKED = 16384, EXPANDED = 32768, COLLAPSED = 65536,
      LIVE_POLITE = 1048576, LIVE_ASSERTIVE = 2097152;
  private static final String ROLE_DESCRIPTION_KEY = "AccessibilityNodeInfo.roleDescription";
  private static final int ACTION_START = 5;
  private static final int ACTION_ACTIVATE = -1, ACTION_INCREMENT = -4, ACTION_DECREMENT = -5;
  // a page along the scroller's axis, which the core takes itself
  private static final int ACTION_PAGE_FORWARD = -6, ACTION_PAGE_BACKWARD = -7;
  // a css scroller's room: forward, backward, a scroller at all
  private static final int SCROLL_FORWARD = 1, SCROLL_BACKWARD = 2, SCROLLER = 4;
  static final int ACTION_UNHANDLED = Integer.MIN_VALUE;

  static final class Description {
    final int flags;
    final int role;
    final byte[][] fields;
    final float[] range;
    final long[] labels;
    // [0..3]: aria-rowcount, aria-colcount (-1 unknown), aria-rowindex, aria-colindex (0 none)
    // [4..7]: aria-pressed (1 false, 2 true, 3 mixed), aria-level, aria-posinset, aria-setsize
    // [8]: required (0 unset, 1 false, 2 true)
    final int[] grid;
    final int scroll;
    // the node holds the page's focus
    final boolean focused;

    Description(int flags, int role, byte[][] fields, float[] range, long[] labels, int[] grid, int scroll,
        boolean focused) {
      this.scroll = scroll;
      this.focused = focused;
      this.flags = flags;
      this.role = role;
      this.fields = fields;
      this.range = range;
      this.labels = labels;
      this.grid = grid;
    }

    String field(int index) {
      byte[] value = fields[index];
      return value == null ? null : new String(value, StandardCharsets.UTF_8);
    }
  }

  private final LongSupplier core;
  private final LongFunction<View> findView;
  private final long node;

  PeachAccessibility(LongSupplier core, long node, LongFunction<View> findView) {
    this.core = core;
    this.node = node;
    this.findView = findView;
  }

  static void setImportance(View view, int flags) {
    int importance = View.IMPORTANT_FOR_ACCESSIBILITY_AUTO;
    if ((flags & HIDDEN) != 0) importance = View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS;
    else if ((flags & EXCLUDED) != 0) importance = View.IMPORTANT_FOR_ACCESSIBILITY_NO;
    // before android 15 automatic hides plain text that neither acts nor listens, so TextView opts in
    else if ((flags & ELEMENT) != 0 || view instanceof TextView)
      importance = View.IMPORTANT_FOR_ACCESSIBILITY_YES;
    if (view.getImportantForAccessibility() != importance)
      view.setImportantForAccessibility(importance);
    boolean group = (flags & (ELEMENT | GROUP)) != 0 && (flags & (HIDDEN | EXCLUDED)) == 0;
    if (view.isScreenReaderFocusable() != group) view.setScreenReaderFocusable(group);
    int live = (flags & LIVE_ASSERTIVE) != 0 ? View.ACCESSIBILITY_LIVE_REGION_ASSERTIVE
        : (flags & LIVE_POLITE) != 0 ? View.ACCESSIBILITY_LIVE_REGION_POLITE
        : View.ACCESSIBILITY_LIVE_REGION_NONE;
    if (view.getAccessibilityLiveRegion() != live) view.setAccessibilityLiveRegion(live);
  }

  @Override public void onInitializeAccessibilityNodeInfo(View view, AccessibilityNodeInfo info) {
    super.onInitializeAccessibilityNodeInfo(view, info);
    // the platform node clips to every parent, even one that draws overflowing children.
    // keep the visible part of the view, including transparent fields over drawn cells. a view
    // clipped to nothing, such as visually hidden text, collapses onto the clip's edge and stays
    // reachable, as in a drawn scroller.
    Rect bounds = new Rect();
    if (view.isShown() && view.getWindowVisibility() == View.VISIBLE && view.getGlobalVisibleRect(bounds)) {
      boolean visible = true;
      Rect clip = new Rect();
      for (ViewParent at = view.getParent(); visible && at instanceof View; at = at.getParent()) {
        View parent = (View) at;
        if (!parent.getClipToOutline()) continue;
        visible = parent.getGlobalVisibleRect(clip);
        bounds.left = Math.min(Math.max(bounds.left, clip.left), clip.right);
        bounds.top = Math.min(Math.max(bounds.top, clip.top), clip.bottom);
        bounds.right = Math.max(Math.min(bounds.right, clip.right), bounds.left);
        bounds.bottom = Math.max(Math.min(bounds.bottom, clip.bottom), bounds.top);
      }
      int[] origin = new int[2];
      view.getRootView().getLocationOnScreen(origin);
      bounds.offset(origin[0], origin[1]);
      info.setBoundsInScreen(bounds);
      info.setVisibleToUser(visible);
    }
    Description description = read(core.getAsLong(), node);
    if (description == null) return;
    populate(info, description);
    if (description.labels != null) for (long handle : description.labels) {
      View labelView = findView.apply(handle);
      if (labelView == null || !labelView.isAttachedToWindow()) continue;
      if (Build.VERSION.SDK_INT >= 36) info.addLabeledBy(labelView);
      else { info.setLabeledBy(labelView); break; }
    }
  }

  static void populate(AccessibilityNodeInfo info, Description description) {
    int flags = description.flags;
    String label = description.field(0);
    String hint = description.field(1);
    String value = description.field(2);
    String id = description.field(3);
    String role = description.field(4);
    if (label != null) info.setContentDescription(label);
    if (hint != null) info.setHintText(hint);
    if (id != null) info.setViewIdResourceName(id);
    int[] grid = description.grid;
    int pressed = grid.length > 4 ? grid[4] : 0;
    int level = grid.length > 5 ? grid[5] : 0;
    int positionInSet = grid.length > 6 ? grid[6] : 0;
    int setSize = grid.length > 7 ? grid[7] : 0;
    AccessibilityAction expandAction = (flags & EXPANDED) != 0 ? AccessibilityAction.ACTION_COLLAPSE
        : (flags & COLLAPSED) != 0 ? AccessibilityAction.ACTION_EXPAND : null;
    boolean canExpandAction = expandAction != null
        && actionIndex(description, expandAction.getId()) != ACTION_UNHANDLED;
    if (Build.VERSION.SDK_INT >= 30) {
      StringBuilder state = null;
      if (value != null && !value.isEmpty()) state = new StringBuilder(value);
      if ((flags & BUSY) != 0) {
        if (state == null) state = new StringBuilder("busy");
        else state.append(", busy");
      }
      if (Build.VERSION.SDK_INT < 36 && ((flags & MIXED) != 0 || pressed == 3)) {
        if (state == null) state = new StringBuilder("partially checked");
        else state.append(", partially checked");
      }
      if (Build.VERSION.SDK_INT < 36 && expandAction != null && !canExpandAction) {
        String expanded = (flags & EXPANDED) != 0 ? "expanded" : "collapsed";
        if (state == null) state = new StringBuilder(expanded);
        else state.append(", ").append(expanded);
      }
      if (grid[2] == 0 && grid[3] == 0 && positionInSet > 0 && setSize > 0) {
        String pos = positionInSet + " of " + setSize;
        if (state == null) state = new StringBuilder(pos);
        else state.append(", ").append(pos);
      }
      if (state != null) info.setStateDescription(state.toString());
    }
    if ((flags & DISABLED) != 0) info.setEnabled(false);
    if (Build.VERSION.SDK_INT >= 36) info.setFieldRequired(grid[8] == 2);
    if ((flags & SELECTED) != 0) info.setSelected(true);
    if (description.focused) {
      info.setFocusable(true);
      info.setFocused(true);
    }
    if (description.range != null) {
      float[] range = description.range;
      info.setRangeInfo(AccessibilityNodeInfo.RangeInfo.obtain(
          AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, range[0], range[1], range[2]));
    }
    if (grid[0] != 0 || grid[1] != 0)
      info.setCollectionInfo(AccessibilityNodeInfo.CollectionInfo.obtain(grid[0], grid[1], false));
    if (grid[2] != 0 || grid[3] != 0)
      info.setCollectionItemInfo(AccessibilityNodeInfo.CollectionItemInfo.obtain(
          Math.max(grid[2] - 1, 0), 1, Math.max(grid[3] - 1, 0), 1, false));
    else if (positionInSet > 0)
      info.setCollectionItemInfo(AccessibilityNodeInfo.CollectionItemInfo.obtain(
          positionInSet - 1, 1, 0, 1, false));
    if (expandAction != null && Build.VERSION.SDK_INT >= 36)
      info.setExpandedState((flags & EXPANDED) != 0 ? AccessibilityNodeInfo.EXPANDED_STATE_FULL
          : AccessibilityNodeInfo.EXPANDED_STATE_COLLAPSED);
    switch (description.role) {
      case 1:
        info.setClassName(pressed != 0 ? ToggleButton.class.getName() : Button.class.getName());
        break;
      case 9:
      case 10: info.setClassName(Button.class.getName()); break;
      case 3: info.setClassName(ImageView.class.getName()); break;
      case 4: info.setClassName(TextView.class.getName()); break;
      case 5:
        info.setHeading(true);
        if (level > 0) info.getExtras().putCharSequence(ROLE_DESCRIPTION_KEY, "heading " + level);
        break;
      case 6: info.setClassName(EditText.class.getName()); break;
      case 7: info.setClassName(SeekBar.class.getName()); break;
      case 8:
      case 12:
      case 13:
        info.setClassName(description.role == 8 ? Switch.class.getName()
            : description.role == 12 ? CheckBox.class.getName() : RadioButton.class.getName());
        info.setCheckable(true);
        break;
    }
    if ("menuitemcheckbox".equals(role)) info.setClassName(CheckBox.class.getName());
    if ("menuitemradio".equals(role)) info.setClassName(RadioButton.class.getName());
    if ((flags & (CHECKED | UNCHECKED | MIXED)) != 0) {
      info.setCheckable(true);
      if (Build.VERSION.SDK_INT >= 36)
        info.setChecked((flags & MIXED) != 0 ? AccessibilityNodeInfo.CHECKED_STATE_PARTIAL
            : (flags & CHECKED) != 0 ? AccessibilityNodeInfo.CHECKED_STATE_TRUE
            : AccessibilityNodeInfo.CHECKED_STATE_FALSE);
      else info.setChecked((flags & CHECKED) != 0);
    } else if (pressed != 0) {
      info.setCheckable(true);
      if (Build.VERSION.SDK_INT >= 36)
        info.setChecked(pressed == 3 ? AccessibilityNodeInfo.CHECKED_STATE_PARTIAL
            : pressed == 2 ? AccessibilityNodeInfo.CHECKED_STATE_TRUE
            : AccessibilityNodeInfo.CHECKED_STATE_FALSE);
      else info.setChecked(pressed == 2);
    }
    if (!info.isEnabled()) return;
    if (canExpandAction) info.addAction(expandAction);
    if ((flags & ACTIVATE) != 0) {
      info.setClickable(true);
      info.addAction(AccessibilityAction.ACTION_CLICK);
    }
    if ((flags & ADJUST) != 0) {
      info.addAction(AccessibilityAction.ACTION_SCROLL_FORWARD);
      info.addAction(AccessibilityAction.ACTION_SCROLL_BACKWARD);
    }
    if ((description.scroll & SCROLLER) != 0) {
      info.setScrollable(true);
      if ((description.scroll & SCROLL_FORWARD) != 0) info.addAction(AccessibilityAction.ACTION_SCROLL_FORWARD);
      if ((description.scroll & SCROLL_BACKWARD) != 0) info.addAction(AccessibilityAction.ACTION_SCROLL_BACKWARD);
    }
    for (int index = ACTION_START; index < description.fields.length; index += 2) {
      String name = description.field(index);
      String actionLabel = description.field(index + 1);
      int action = actionId(name, (index - ACTION_START) / 2);
      if (action == AccessibilityAction.ACTION_CLICK.getId()) info.setClickable(true);
      if (action == AccessibilityAction.ACTION_LONG_CLICK.getId()) info.setLongClickable(true);
      info.addAction(new AccessibilityAction(action, actionLabel));
    }
  }

  @Override public boolean performAccessibilityAction(View view, int action, Bundle arguments) {
    long handle = core.getAsLong();
    int index = actionIndex(read(handle, node), action);
    return index == ACTION_UNHANDLED ? super.performAccessibilityAction(view, action, arguments)
        : perform(handle, node, index);
  }

  static int actionIndex(Description description, int action) {
    if (description == null || (description.flags & DISABLED) != 0) return ACTION_UNHANDLED;
    boolean activateAction = action == AccessibilityAction.ACTION_CLICK.getId()
        || (action == AccessibilityAction.ACTION_EXPAND.getId() && (description.flags & COLLAPSED) != 0)
        || (action == AccessibilityAction.ACTION_COLLAPSE.getId() && (description.flags & EXPANDED) != 0);
    for (int field = ACTION_START; field < description.fields.length; field += 2) {
      int index = (field - ACTION_START) / 2;
      int id = actionId(description.field(field), index);
      if (id == action || (activateAction && id == AccessibilityAction.ACTION_CLICK.getId())) return index;
    }
    if (activateAction && (description.flags & ACTIVATE) != 0)
      return ACTION_ACTIVATE;
    if ((description.flags & ADJUST) != 0) {
      if (action == AccessibilityAction.ACTION_SCROLL_FORWARD.getId()) return ACTION_INCREMENT;
      if (action == AccessibilityAction.ACTION_SCROLL_BACKWARD.getId()) return ACTION_DECREMENT;
    }
    if ((description.scroll & SCROLLER) != 0) {
      if (action == AccessibilityAction.ACTION_SCROLL_FORWARD.getId()) return ACTION_PAGE_FORWARD;
      if (action == AccessibilityAction.ACTION_SCROLL_BACKWARD.getId()) return ACTION_PAGE_BACKWARD;
    }
    return ACTION_UNHANDLED;
  }

  private static int actionId(String name, int index) {
    if ("activate".equals(name)) return AccessibilityAction.ACTION_CLICK.getId();
    if ("longpress".equals(name)) return AccessibilityAction.ACTION_LONG_CLICK.getId();
    if ("increment".equals(name)) return AccessibilityAction.ACTION_SCROLL_FORWARD.getId();
    if ("decrement".equals(name)) return AccessibilityAction.ACTION_SCROLL_BACKWARD.getId();
    return 0x7f130000 + index;
  }

  static native Description read(long core, long node);
  static native boolean perform(long core, long node, int action);
}
