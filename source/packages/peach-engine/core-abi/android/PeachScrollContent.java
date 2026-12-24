package dev.peach.core;

import android.content.Context;
import android.widget.FrameLayout;

// a css scroller's content: its box and what css hides past that, whatever the children's frames reach
final class PeachScrollContent extends FrameLayout {
  private int across, down;

  PeachScrollContent(Context context) { super(context); }

  void setHidden(int nextAcross, int nextDown) {
    if (across == nextAcross && down == nextDown) return;
    across = nextAcross;
    down = nextDown;
    requestLayout();
  }

  @Override protected void onMeasure(int widthSpec, int heightSpec) {
    super.onMeasure(widthSpec, heightSpec);
    // a scroll view measures its content with its own size in both specs
    setMeasuredDimension(MeasureSpec.getSize(widthSpec) + across, MeasureSpec.getSize(heightSpec) + down);
  }
}
