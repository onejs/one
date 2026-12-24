package dev.peach.core;

import android.content.Context;
import android.graphics.Rect;
import android.os.Build;
import android.os.Bundle;
import android.util.LongSparseArray;
import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewParent;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.widget.TextView;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.function.LongFunction;

final class PeachDrawnAccessibility extends AccessibilityNodeProvider {
  private static final int NONE = Integer.MIN_VALUE;
  private static final int WORDS = 7;
  // a row's last word. a named box is there for its test id alone, and assistive tech passes over it
  private static final int ELEMENT = 0, TEXT = 1, NAMED = 2;

  private static final class Node {
    final long handle;
    final int id;
    final long parent;
    final Rect bounds;
    final int kind;
    final ArrayList<Node> children = new ArrayList<>();

    Node(long handle, int id, long parent, Rect bounds, int kind) {
      this.handle = handle;
      this.id = id;
      this.parent = parent;
      this.bounds = bounds;
      this.kind = kind;
    }
  }

  private final View host;
  private final LongFunction<View> realPeer;
  private final AccessibilityManager manager;
  private final long core;
  private final int surface;
  private final long scope;
  private final long[] revision = new long[3];
  private final int[] screen = new int[2];
  private final LongSparseArray<Node> handles = new LongSparseArray<>();
  private final SparseArray<Node> ids = new SparseArray<>();
  private final ArrayList<Node> roots = new ArrayList<>();
  private final ArrayList<Node> paintOrder = new ArrayList<>();
  private int nextId;
  private int focused = NONE;
  private int hovered = NONE;

  PeachDrawnAccessibility(View host, long core, int surface, long scope,
                          LongFunction<View> realPeer) {
    this.host = host;
    this.core = core;
    this.surface = surface;
    this.scope = scope;
    this.realPeer = realPeer;
    manager = host.getContext().getSystemService(AccessibilityManager.class);
  }

  private void update() {
    long[] rows = read(core, surface, scope, revision);
    if (rows == null) return;
    float density = host.getResources().getDisplayMetrics().density;
    LongSparseArray<Node> previous = handles.clone();
    handles.clear();
    ids.clear();
    roots.clear();
    paintOrder.clear();
    for (int at = 0; at < rows.length; at += WORDS) {
      long handle = rows[at], parent = rows[at + 1];
      int left = Math.round((float) Double.longBitsToDouble(rows[at + 2]) * density);
      int top = Math.round((float) Double.longBitsToDouble(rows[at + 3]) * density);
      int right = Math.round((float) Double.longBitsToDouble(rows[at + 4]) * density);
      int bottom = Math.round((float) Double.longBitsToDouble(rows[at + 5]) * density);
      Node prior = previous.get(handle);
      Node node = new Node(handle, prior == null ? nextId++ : prior.id, parent,
          new Rect(left, top, right, bottom), (int) rows[at + 6]);
      handles.put(handle, node);
      ids.put(node.id, node);
      paintOrder.add(node);
      Node owner = handles.get(parent);
      if (owner == null) roots.add(node);
      else owner.children.add(node);
    }
    if (ids.get(focused) == null) focused = NONE;
    if (ids.get(hovered) == null) hovered = NONE;
  }

  @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) {
    update();
    if (id == HOST_VIEW_ID) {
      AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(host);
      host.onInitializeAccessibilityNodeInfo(info);
      for (Node child : roots) info.addChild(host, child.id);
      return info;
    }
    Node node = ids.get(id);
    return node == null ? null : info(node);
  }

  private AccessibilityNodeInfo info(Node node) {
    PeachAccessibility.Description description = PeachAccessibility.read(core, node.handle);
    if (description == null) return null;
    AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(host, node.id);
    info.setPackageName(host.getContext().getPackageName());
    info.setClassName(node.kind == TEXT ? TextView.class.getName() : View.class.getName());
    info.setEnabled(host.isEnabled());
    Node parent = handles.get(node.parent);
    if (parent == null) info.setParent(host);
    else info.setParent(host, parent.id);
    for (Node child : node.children) info.addChild(host, child.id);
    if (node.kind == NAMED) info.setViewIdResourceName(description.field(3));
    else PeachAccessibility.populate(info, description);
    if (node.kind == TEXT && info.getContentDescription() == null) {
      byte[] text = readText(core, node.handle);
      if (text != null) info.setText(new String(text, StandardCharsets.UTF_8));
    }
    if (description.labels != null) for (long handle : description.labels) {
      Node label = handles.get(handle);
      View labelView = label == null ? realPeer.apply(handle) : host;
      if (labelView == null || !labelView.isAttachedToWindow()) continue;
      if (Build.VERSION.SDK_INT >= 36) {
        if (label == null) info.addLabeledBy(labelView);
        else info.addLabeledBy(host, label.id);
      } else {
        if (label == null) info.setLabeledBy(labelView);
        else info.setLabeledBy(host, label.id);
        break;
      }
    }
    info.setScreenReaderFocusable(node.kind == TEXT || node.kind == ELEMENT &&
        (description.flags & (PeachAccessibility.ELEMENT | PeachAccessibility.GROUP)) != 0);
    info.setFocusable(info.isFocusable() || info.isScreenReaderFocusable() || info.isClickable());
    info.setAccessibilityFocused(focused == node.id);
    info.addAction(focused == node.id ? AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS
        : AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS);
    Rect bounds = new Rect(node.bounds);
    host.getLocationOnScreen(screen);
    bounds.offset(screen[0], screen[1]);
    info.setBoundsInScreen(bounds);
    if (parent != null) {
      screen[0] += parent.bounds.left;
      screen[1] += parent.bounds.top;
    }
    bounds.offset(-screen[0], -screen[1]);
    info.setBoundsInParent(bounds);
    // an element clipped to nothing, such as a visually hidden input, stays reachable as on the page
    info.setVisibleToUser(host.isShown());
    return info;
  }

  @Override public AccessibilityNodeInfo findFocus(int focus) {
    if (focus == AccessibilityNodeInfo.FOCUS_ACCESSIBILITY) return createAccessibilityNodeInfo(focused);
    update();
    Node node = handles.get(focus(core, surface));
    return node == null ? null : info(node);
  }

  @Override public List<AccessibilityNodeInfo> findAccessibilityNodeInfosByText(String text, int id) {
    update();
    String query = text.toLowerCase(Locale.ROOT);
    ArrayList<AccessibilityNodeInfo> found = new ArrayList<>();
    if (id == HOST_VIEW_ID) for (Node node : roots) findText(node, query, found);
    else {
      Node node = ids.get(id);
      if (node != null) findText(node, query, found);
    }
    return found;
  }

  private void findText(Node node, String query, ArrayList<AccessibilityNodeInfo> found) {
    AccessibilityNodeInfo info = info(node);
    if (info != null) {
      CharSequence label = info.getContentDescription();
      if (label == null) label = info.getText();
      if (label != null && label.toString().toLowerCase(Locale.ROOT).contains(query)) found.add(info);
    }
    for (Node child : node.children) findText(child, query, found);
  }

  @Override public boolean performAction(int id, int action, Bundle arguments) {
    if (id == HOST_VIEW_ID) return host.performAccessibilityAction(action, arguments);
    update();
    Node node = ids.get(id);
    if (node == null) return false;
    if (action == AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS) {
      if (focused == id || !manager.isEnabled() || !manager.isTouchExplorationEnabled()) return false;
      int previous = focused;
      focused = id;
      send(previous, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
      send(id, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED);
      return true;
    }
    if (action == AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS) {
      if (focused != id) return false;
      focused = NONE;
      send(id, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
      return true;
    }
    int index = PeachAccessibility.actionIndex(PeachAccessibility.read(core, node.handle), action);
    return index != PeachAccessibility.ACTION_UNHANDLED && PeachAccessibility.perform(core, node.handle, index);
  }

  boolean hover(MotionEvent event) {
    if (!manager.isEnabled() || !manager.isTouchExplorationEnabled()) return false;
    update();
    int id = NONE;
    if (event.getActionMasked() != MotionEvent.ACTION_HOVER_EXIT) {
      host.getLocationOnScreen(screen);
      int x = (int) event.getRawX() - screen[0], y = (int) event.getRawY() - screen[1];
      for (int at = paintOrder.size() - 1; at >= 0; --at) {
        Node node = paintOrder.get(at);
        if (node.kind != NAMED && node.bounds.contains(x, y)) {
          id = node.id;
          break;
        }
      }
    }
    int previous = hovered;
    hovered = id;
    if (id != previous) {
      send(id, AccessibilityEvent.TYPE_VIEW_HOVER_ENTER);
      send(previous, AccessibilityEvent.TYPE_VIEW_HOVER_EXIT);
    }
    return id != NONE || previous != NONE;
  }

  private void send(int id, int type) {
    Node node = ids.get(id);
    ViewParent parent = host.getParent();
    if (node == null || parent == null) return;
    AccessibilityNodeInfo info = info(node);
    if (info == null) return;
    AccessibilityEvent event = AccessibilityEvent.obtain(type);
    event.setSource(host, id);
    event.setPackageName(info.getPackageName());
    event.setClassName(info.getClassName());
    event.setContentDescription(info.getContentDescription());
    if (info.getText() != null) event.getText().add(info.getText());
    event.setEnabled(info.isEnabled());
    parent.requestSendAccessibilityEvent(host, event);
  }

  private static native long[] read(long core, int surface, long scope, long[] revision);
  private static native byte[] readText(long core, long node);
  private static native long focus(long core, int surface);
}
