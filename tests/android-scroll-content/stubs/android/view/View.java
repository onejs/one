package android.view;

import android.content.Context;
import android.content.res.Resources;

// a view as its parent measures and lays it out
public class View {
  public static class MeasureSpec {
    public static final int UNSPECIFIED = 0, EXACTLY = 1 << 30, AT_MOST = 2 << 30;

    public static int makeMeasureSpec(int size, int mode) { return size | mode; }
    public static int getSize(int spec) { return spec & ~(3 << 30); }
    public static int getMode(int spec) { return spec & 3 << 30; }
  }

  ViewGroup parent;
  ViewGroup.LayoutParams params;
  private boolean layoutRequested = true;
  private int left, top, right, bottom, measuredWidth, measuredHeight, scrollX, scrollY;

  public View(Context context) {}
  public final int getWidth() { return right - left; }
  public final int getHeight() { return bottom - top; }
  public final int getRight() { return right; }
  public final int getBottom() { return bottom; }
  public final int getMeasuredWidth() { return measuredWidth; }
  public final int getMeasuredHeight() { return measuredHeight; }
  public int getPaddingRight() { return 0; }
  public int getPaddingBottom() { return 0; }
  public final int getScrollX() { return scrollX; }
  public final int getScrollY() { return scrollY; }
  public void scrollTo(int x, int y) {
    scrollX = x;
    scrollY = y;
  }
  public Resources getResources() { return new Resources(); }
  public ViewTreeObserver getViewTreeObserver() { return new ViewTreeObserver(); }
  public void invalidate() {}
  public void requestLayout() {
    layoutRequested = true;
    if (parent != null) ((View) parent).requestLayout();
  }

  protected void onAttachedToWindow() {}
  protected void onDetachedFromWindow() {}
  protected void onMeasure(int widthSpec, int heightSpec) {
    setMeasuredDimension(MeasureSpec.getSize(widthSpec), MeasureSpec.getSize(heightSpec));
  }
  protected final void setMeasuredDimension(int width, int height) {
    measuredWidth = width;
    measuredHeight = height;
  }
  public final void measure(int widthSpec, int heightSpec) { onMeasure(widthSpec, heightSpec); }
  protected void onLayout(boolean changed, int nextLeft, int nextTop, int nextRight, int nextBottom) {}
  public final void layout(int nextLeft, int nextTop, int nextRight, int nextBottom) {
    left = nextLeft;
    top = nextTop;
    right = nextRight;
    bottom = nextBottom;
    layoutRequested = false;
    onLayout(true, left, top, right, bottom);
  }

  // the window's own: its size, and whether a request made it lay the view out
  public final void window(int width, int height) {
    measure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(height, MeasureSpec.EXACTLY));
    layout(0, 0, width, height);
    layoutRequested = true;
  }
  public final boolean lays() {
    if (!layoutRequested) return false;
    window(getWidth(), getHeight());
    layoutRequested = false;
    return true;
  }
}
