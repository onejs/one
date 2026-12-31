package dev.peach.core;

import android.view.View;
import android.view.animation.AnimationUtils;
import java.util.ArrayList;

// android takes a coasting scroll view's step as it draws the view, after the frame placed what follows
// the scroll. so a view that asks to go on takes its step here, at the start of the next frame
final class PeachScrollSteps {
  private final ArrayList<View> coasting = new ArrayList<>();
  private final Runnable requestFrame;
  private boolean stepping;

  PeachScrollSteps(Runnable requestFrame) { this.requestFrame = requestFrame; }

  // a coast asks for its next frame after a step that moved nothing too, as its first one or one at an edge
  void goesOn(View scroll) {
    if (!scheduled(scroll)) coasting.add(scroll);
    requestFrame.run();
  }

  boolean scheduled(View scroll) { return coasting.contains(scroll); }

  // whether a coast goes on. a frame asked for within one's own turn is taken for that one, so the
  // answer has to ask for the next
  boolean step() {
    for (int i = coasting.size() - 1; i >= 0; i--) {
      View scroll = coasting.remove(i);
      if (!scroll.isAttachedToWindow()) continue;
      stepping = true;
      scroll.computeScroll();
      stepping = false;
      // the step's own ask is answered in the frame after this one
      scroll.invalidate();
    }
    return !coasting.isEmpty();
  }

  // the frame after a late one can have the same time. the step refused then is due in the next
  boolean due(View scroll, Once once) {
    if (once.now()) return true;
    if (stepping) goesOn(scroll);
    return false;
  }

  // the view is asked for its step again as it is drawn. a second one would move it on, since some of
  // android's scrollers smooth the times they are asked at
  static final class Once {
    private long stepped;

    boolean now() {
      long time = AnimationUtils.currentAnimationTimeMillis();
      if (time == stepped) return false;
      stepped = time;
      return true;
    }
  }
}
