package android.content;

import android.view.accessibility.AccessibilityManager;

public class Context {
  public String getPackageName() { return "dev.peach.check"; }
  public <T> T getSystemService(Class<T> type) { return type.cast(new AccessibilityManager()); }
}
