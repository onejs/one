package android.view.accessibility;

import android.graphics.Rect;
import android.view.View;
import java.util.ArrayList;
import java.util.List;

public class AccessibilityNodeInfo {
  public static final int FOCUS_ACCESSIBILITY = 2, ACTION_ACCESSIBILITY_FOCUS = 64, ACTION_CLEAR_ACCESSIBILITY_FOCUS = 128;

  private final List<Integer> children = new ArrayList<>();
  private int id = AccessibilityNodeProvider.HOST_VIEW_ID;
  private String resource;
  private CharSequence description, text, packageName, className;
  private Rect bounds;
  private boolean enabled, focusable, screenReaderFocusable;

  public static AccessibilityNodeInfo obtain(View host) { return new AccessibilityNodeInfo(); }
  public static AccessibilityNodeInfo obtain(View host, int id) {
    AccessibilityNodeInfo info = new AccessibilityNodeInfo();
    info.id = id;
    return info;
  }

  public int id() { return id; }
  public List<Integer> childIds() { return children; }
  public int children() { return children.size(); }
  public String bounds() { return bounds.left + "," + bounds.top + " " + bounds.right + "," + bounds.bottom; }

  public void setParent(View host) {}
  public void setParent(View host, int id) {}
  public void addChild(View host, int child) { children.add(child); }
  public void setPackageName(CharSequence name) { packageName = name; }
  public CharSequence getPackageName() { return packageName; }
  public void setClassName(CharSequence name) { className = name; }
  public CharSequence getClassName() { return className; }
  public void setEnabled(boolean next) { enabled = next; }
  public boolean isEnabled() { return enabled; }
  public void setViewIdResourceName(String name) { resource = name; }
  public String getViewIdResourceName() { return resource; }
  public void setContentDescription(CharSequence next) { description = next; }
  public CharSequence getContentDescription() { return description; }
  public void setText(CharSequence next) { text = next; }
  public CharSequence getText() { return text; }
  public void addLabeledBy(View label) {}
  public void addLabeledBy(View host, int id) {}
  public void setLabeledBy(View label) {}
  public void setLabeledBy(View host, int id) {}
  public void setScreenReaderFocusable(boolean next) { screenReaderFocusable = next; }
  public boolean isScreenReaderFocusable() { return screenReaderFocusable; }
  public void setFocusable(boolean next) { focusable = next; }
  public boolean isFocusable() { return focusable; }
  public boolean isClickable() { return false; }
  public void setAccessibilityFocused(boolean focused) {}
  public void addAction(int action) {}
  public void setBoundsInScreen(Rect next) { bounds = new Rect(next); }
  public void setBoundsInParent(Rect next) {}
  public void setVisibleToUser(boolean visible) {}
}
