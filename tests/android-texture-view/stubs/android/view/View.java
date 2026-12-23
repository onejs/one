package android.view;

import android.content.Context;

public class View {
  public static final int VISIBLE = 0, INVISIBLE = 4;
  private int width, height;
  protected boolean dirty;

  public View(Context context) {}
  public final int getWidth() { return width; }
  public final int getHeight() { return height; }
  public boolean isHardwareAccelerated() { return true; }
  public void invalidate() { dirty = true; }
  public boolean isDirty() { return dirty; }
  protected void onAttachedToWindow() {}
  protected void onLayout(boolean changed, int left, int top, int right, int bottom) {}
  public final void layout(int left, int top, int right, int bottom) {
    width = right - left;
    height = bottom - top;
    onLayout(true, left, top, right, bottom);
  }
}
