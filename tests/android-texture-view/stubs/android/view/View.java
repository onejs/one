package android.view;

import android.content.Context;

// a view alone in its dialog. attach, traverse, stop and show are the window's
public class View {
  public static final int VISIBLE = 0, GONE = 8;

  private int width, height;
  private boolean dirty = true;

  public View(Context context) {}
  public final int getWidth() { return width; }
  public final int getHeight() { return height; }
  public boolean isHardwareAccelerated() { return true; }
  public void invalidate() { dirty = true; }
  protected void onAttachedToWindow() {}
  protected void onLayout(boolean changed, int left, int top, int right, int bottom) {}
  protected void onWindowVisibilityChanged(int visibility) {}
  protected void destroyHardwareResources() {}
  protected void draw() {}

  public final void attach(int nextWidth, int nextHeight) {
    onAttachedToWindow();
    onWindowVisibilityChanged(VISIBLE);
    width = nextWidth;
    height = nextHeight;
    onLayout(true, 0, 0, width, height);
  }
  public final void traverse() {
    if (!dirty) return;
    dirty = false;
    draw();
  }
  // a window drops its layers as its activity stops, and only an activity's own hides its views
  public final void stop() {
    onWindowVisibilityChanged(GONE);
    destroyHardwareResources();
  }
  public final void show() {
    dirty = true;
    onWindowVisibilityChanged(VISIBLE);
  }
}
