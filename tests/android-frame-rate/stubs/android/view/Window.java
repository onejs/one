package android.view;

import android.content.Context;

public class Window {
  private final Context context;
  private final WindowManager.LayoutParams attributes = new WindowManager.LayoutParams();
  private int layouts;

  public Window(Context context) { this.context = context; }
  public final Context getContext() { return context; }
  public final WindowManager.LayoutParams getAttributes() { return attributes; }
  // the window manager lays a window out for each change
  public void setAttributes(WindowManager.LayoutParams changed) {
    attributes.preferredRefreshRate = changed.preferredRefreshRate;
    layouts++;
  }
  public final int layouts() { return layouts; }
}
