package dev.peach.core;

import android.graphics.Canvas;
import android.view.View;

// a box whose border insets its padding box clips its children there, inside the outline
final class PeachContentClip {
  private final View view;
  private PeachBackground background;

  PeachContentClip(View view) { this.view = view; }

  void follow(PeachBackground next) {
    if (background == next) return;
    background = next;
    view.invalidate();
  }

  // returns the canvas's state before the clip
  int apply(Canvas canvas) {
    int saved = canvas.save();
    if (background == null || background.contentClip == null) return saved;
    // the canvas has moved with the view's scroll, and the padding box has not
    canvas.translate(view.getScrollX(), view.getScrollY());
    canvas.clipPath(background.contentClip);
    canvas.translate(-view.getScrollX(), -view.getScrollY());
    return saved;
  }
}
