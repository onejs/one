package android.view;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;

// a view in a window's tree
public class View {
  public static final int VISIBLE = 0, IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS = 4;

  private final Context context;
  private int width, height;
  Window window;
  ViewGroup.LayoutParams params;

  public View(Context context) { this.context = context; }
  public final Context getContext() { return context; }
  public final int getWidth() { return width; }
  public final int getHeight() { return height; }
  public Handler getHandler() { return new Handler(Looper.getMainLooper()); }
  public ViewTreeObserver getViewTreeObserver() { return window.observer; }
  public boolean isShown() { return window != null; }
  public boolean hasWindowFocus() { return window != null && window.focused; }
  public boolean isHardwareAccelerated() { return true; }
  public void getLocationInWindow(int[] at) {}
  public void setTranslationZ(float z) {}
  public void setImportantForAccessibility(int mode) {}
  public void invalidate() { if (window != null) window.dirty = true; }

  protected void onAttachedToWindow() {}
  protected void onDetachedFromWindow() {}
  protected void onLayout(boolean changed, int left, int top, int right, int bottom) {}
  protected void onWindowVisibilityChanged(int visibility) {}
  protected void draw() {}

  void attach(Window next) {
    window = next;
    onAttachedToWindow();
  }

  void detach() {
    onDetachedFromWindow();
    window = null;
  }

  final void layout(int nextWidth, int nextHeight) {
    boolean changed = width != nextWidth || height != nextHeight;
    width = nextWidth;
    height = nextHeight;
    onLayout(changed, 0, 0, width, height);
  }
}
