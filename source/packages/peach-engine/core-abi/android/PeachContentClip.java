package dev.peach.core;

import android.graphics.Canvas;
import android.graphics.Path;
import android.view.View;

// clips a box's children to its padding box where clipping the view to its outline can't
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
    Path clip = background == null ? null : background.contentClip();
    if (clip == null) return saved;
    // the canvas has moved with the view's scroll, and the padding box has not
    canvas.translate(view.getScrollX(), view.getScrollY());
    canvas.clipPath(clip);
    canvas.translate(-view.getScrollX(), -view.getScrollY());
    return saved;
  }
}
