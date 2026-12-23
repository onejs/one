package android.widget;

import android.content.Context;
import android.view.ViewGroup;

public class ScrollView extends FrameLayout {
  public ScrollView(Context context) { super(context); }

  // its content may be any height, and hears the scroll view's own
  @Override protected int heightSpec(int spec, ViewGroup.LayoutParams child) {
    return MeasureSpec.makeMeasureSpec(MeasureSpec.getSize(spec), MeasureSpec.UNSPECIFIED);
  }

  public int range() { return Math.max(0, getChildAt(0).getHeight() - getHeight()); }
}
