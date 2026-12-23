package dev.peach.core;

import android.content.Context;
import android.view.View;

// a scroller the core draws, which this check has none of
final class PeachDrawnSurface extends View {
  PeachDrawnSurface(Context context) { super(context); }

  boolean hiddenContent(float[] into) { return false; }
}
