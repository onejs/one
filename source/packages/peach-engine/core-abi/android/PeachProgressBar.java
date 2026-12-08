package dev.peach.core;

import android.content.Context;
import android.graphics.PorterDuff;
import android.graphics.drawable.Drawable;
import android.widget.FrameLayout;
import android.widget.ProgressBar;

final class PeachProgressBar extends FrameLayout {
  private static final int MAX_PROGRESS = 1000;
  private ProgressBar progress;
  private int style;

  PeachProgressBar(Context context) {
    super(context);
  }

  static final class Props {
    final String style;
    final boolean indeterminate, animating;
    final double progress;
    final Integer color;

    Props(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      style = record.string("");
      indeterminate = record.flag();
      progress = record.number();
      animating = record.flag();
      color = record.color();
    }
  }

  void configure(Props props) {
    int nextStyle = styleAttribute(props.style);
    if (style != nextStyle) {
      style = nextStyle;
      removeAllViews();
      progress = new ProgressBar(getContext(), null, style);
      progress.setMax(MAX_PROGRESS);
      addView(progress, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
    }
    progress.setIndeterminate(props.indeterminate);
    progress.setProgress((int) (props.progress * MAX_PROGRESS));
    progress.setVisibility(props.animating ? VISIBLE : INVISIBLE);
    Drawable drawable = props.indeterminate ? progress.getIndeterminateDrawable()
        : progress.getProgressDrawable();
    if (drawable == null) return;
    if (props.color != null)
      drawable.setColorFilter(props.color, PorterDuff.Mode.SRC_IN);
    else
      drawable.clearColorFilter();
  }

  private static int styleAttribute(String name) {
    switch (name) {
      case "Horizontal": return android.R.attr.progressBarStyleHorizontal;
      case "Small": return android.R.attr.progressBarStyleSmall;
      case "Large": return android.R.attr.progressBarStyleLarge;
      case "Inverse": return android.R.attr.progressBarStyleInverse;
      case "SmallInverse": return android.R.attr.progressBarStyleSmallInverse;
      case "LargeInverse": return android.R.attr.progressBarStyleLargeInverse;
      default: return android.R.attr.progressBarStyle;
    }
  }
}
