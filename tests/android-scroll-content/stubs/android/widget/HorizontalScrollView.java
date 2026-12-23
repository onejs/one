package android.widget;

import android.content.Context;
import android.view.ViewGroup;

public class HorizontalScrollView extends FrameLayout {
  public HorizontalScrollView(Context context) { super(context); }

  // its content may be any width, and hears the scroll view's own
  @Override protected int widthSpec(int spec, ViewGroup.LayoutParams child) {
    return MeasureSpec.makeMeasureSpec(MeasureSpec.getSize(spec), MeasureSpec.UNSPECIFIED);
  }

  public int range() { return Math.max(0, getChildAt(0).getWidth() - getWidth()); }
}
