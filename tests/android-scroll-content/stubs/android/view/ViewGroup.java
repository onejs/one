package android.view;

import android.content.Context;
import android.graphics.Canvas;
import java.util.ArrayList;
import java.util.List;

public class ViewGroup extends View {
  public static class LayoutParams {
    public static final int MATCH_PARENT = -1, WRAP_CONTENT = -2;

    public int width, height, leftMargin, topMargin;

    public LayoutParams(int width, int height) {
      this.width = width;
      this.height = height;
    }
  }

  private final List<View> children = new ArrayList<>();

  public ViewGroup(Context context) { super(context); }
  public int getChildCount() { return children.size(); }
  public View getChildAt(int index) { return index < children.size() ? children.get(index) : null; }
  public void addView(View child, LayoutParams params) {
    child.parent = this;
    child.params = params;
    children.add(child);
  }
  protected void dispatchDraw(Canvas canvas) {}

  protected static LayoutParams paramsOf(View child) { return child.params; }

  // Android's own rule for what a parent's spec leaves a child
  public static int getChildMeasureSpec(int spec, int used, int size) {
    if (size >= 0) return MeasureSpec.makeMeasureSpec(size, MeasureSpec.EXACTLY);
    int left = Math.max(0, MeasureSpec.getSize(spec) - used), mode = MeasureSpec.getMode(spec);
    return MeasureSpec.makeMeasureSpec(left,
        size == LayoutParams.WRAP_CONTENT && mode == MeasureSpec.EXACTLY ? MeasureSpec.AT_MOST : mode);
  }
}
