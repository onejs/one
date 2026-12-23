package android.widget;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;

public class FrameLayout extends ViewGroup {
  public static class LayoutParams extends ViewGroup.LayoutParams {
    public LayoutParams(int width, int height) { super(width, height); }
  }

  public FrameLayout(Context context) { super(context); }

  protected int widthSpec(int spec, ViewGroup.LayoutParams child) { return getChildMeasureSpec(spec, child.leftMargin, child.width); }
  protected int heightSpec(int spec, ViewGroup.LayoutParams child) { return getChildMeasureSpec(spec, child.topMargin, child.height); }

  // as large as its children's frames reach, where its parent leaves that to it
  @Override protected void onMeasure(int widthSpec, int heightSpec) {
    int width = 0, height = 0;
    for (int index = 0; index < getChildCount(); index++) {
      View child = getChildAt(index);
      ViewGroup.LayoutParams params = paramsOf(child);
      child.measure(widthSpec(widthSpec, params), heightSpec(heightSpec, params));
      width = Math.max(width, params.leftMargin + child.getMeasuredWidth());
      height = Math.max(height, params.topMargin + child.getMeasuredHeight());
    }
    setMeasuredDimension(resolve(width, widthSpec), resolve(height, heightSpec));
  }

  private static int resolve(int size, int spec) {
    int given = MeasureSpec.getSize(spec);
    switch (MeasureSpec.getMode(spec)) {
      case MeasureSpec.EXACTLY: return given;
      case MeasureSpec.AT_MOST: return Math.min(size, given);
      default: return size;
    }
  }

  @Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
    for (int index = 0; index < getChildCount(); index++) {
      View child = getChildAt(index);
      ViewGroup.LayoutParams params = paramsOf(child);
      child.layout(params.leftMargin, params.topMargin,
          params.leftMargin + child.getMeasuredWidth(), params.topMargin + child.getMeasuredHeight());
    }
  }
}
