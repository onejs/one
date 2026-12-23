package android.view;

import android.content.Context;
import android.content.res.Resources;
import android.os.Bundle;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import java.util.ArrayList;
import java.util.List;

// a scroller's surface at a place on the screen, whose parent keeps what it sends to assistive tech
public class View {
  public final List<AccessibilityEvent> events = new ArrayList<>();
  private final Context context;
  private final int x, y;

  public View(Context context, int x, int y) {
    this.context = context;
    this.x = x;
    this.y = y;
  }
  public Context getContext() { return context; }
  public Resources getResources() { return new Resources(); }
  public boolean isEnabled() { return true; }
  public boolean isShown() { return true; }
  public boolean isAttachedToWindow() { return true; }
  public ViewParent getParent() { return (child, event) -> events.add(event); }
  public void getLocationOnScreen(int[] at) {
    at[0] = x;
    at[1] = y;
  }
  public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {}
  public boolean performAccessibilityAction(int action, Bundle arguments) { return false; }
}
