package android.view.accessibility;

import android.view.View;
import java.util.ArrayList;
import java.util.List;

public class AccessibilityEvent {
  public static final int TYPE_VIEW_HOVER_ENTER = 128, TYPE_VIEW_HOVER_EXIT = 256,
      TYPE_VIEW_ACCESSIBILITY_FOCUSED = 32768, TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED = 65536;

  public int type, source;
  private final List<CharSequence> text = new ArrayList<>();

  public static AccessibilityEvent obtain(int type) {
    AccessibilityEvent event = new AccessibilityEvent();
    event.type = type;
    return event;
  }
  public void setSource(View host, int id) { source = id; }
  public void setPackageName(CharSequence name) {}
  public void setClassName(CharSequence name) {}
  public void setContentDescription(CharSequence description) {}
  public List<CharSequence> getText() { return text; }
  public void setEnabled(boolean enabled) {}
}
