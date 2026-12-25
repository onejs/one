package dev.peach.core;

import android.view.View;
import android.view.animation.AnimationUtils;
import java.util.ArrayList;
import java.util.List;
import java.util.Random;
import java.util.function.LongToDoubleFunction;

public class ScrollStepsCheck {
  private static final int REFRESH = 8;
  private static final Coast FLING = new Coast(600, elapsed -> 4_000 * Math.sin(elapsed * Math.PI / 1_200));
  // past the list's edge android holds the scroll where it may go no further, and springs it back once it slowed
  private static final Coast PAST_THE_EDGE = new Coast(400, elapsed ->
      elapsed < 100 ? elapsed * 10 : elapsed < 250 ? 1_018 : 1_018 - (elapsed - 250) * 0.12);
  private static final Coast SHORT = new Coast(REFRESH, elapsed -> elapsed);

  public static void main(String[] args) {
    for (Turn turn : Turn.values()) {
      rests("a fling", FLING, 3, turn);
      rests("a fling that begins at the frame's own time", FLING, 0, turn);
      rests("a fling past the list's edge", PAST_THE_EDGE, 3, turn);
      rests("a fling of a single frame", SHORT, 0, turn);
    }
    for (long seed = 0; seed < 5_000; seed++) anyOrder(seed);
    System.out.println("a coast steps before the frame that shows it, and comes to its rest");
  }

  // began so many ms before the first frame that may show it
  private static void rests(String what, Coast coast, int before, Turn turn) {
    int alone = frames(new Window(turn, false), coast, before, what);
    int stepped = frames(new Window(turn, true), coast, before, what);
    if (stepped != alone)
      throw new AssertionError(what + " rests after " + stepped + " frames, where Android's own takes " + alone);
  }

  private static int frames(Window window, Coast coast, int before, String what) {
    Scroll scroll = window.scroll();
    window.requestFrame();
    scroll.fling(coast, before);
    int frames = 0;
    while (scroll.coast != null && frames < 1_000) {
      window.vsync();
      frames++;
    }
    if (scroll.coast != null || scroll.place != coast.at(coast.lasts()))
      throw new AssertionError(what + " stands still at " + scroll.place + ", short of its rest at "
          + coast.at(coast.lasts()));
    return frames;
  }

  // two views a finger flings again as they coast, until one of them leaves the window
  private static void anyOrder(long seed) {
    Random random = new Random(seed);
    Window window = new Window(Turn.values()[random.nextInt(2)], true);
    Scroll[] scrolls = {window.scroll(), window.scroll()};
    Coast[] coasts = {FLING, PAST_THE_EDGE, SHORT};
    for (int step = 0; step < 200; step++) {
      Scroll scroll = scrolls[random.nextInt(2)];
      if (random.nextInt(12) == 0) scroll.fling(coasts[random.nextInt(3)], random.nextInt(REFRESH));
      if (random.nextInt(4) == 0) window.requestFrame();
      if (random.nextInt(400) == 0) scroll.attached = false;
      window.vsync();
    }
    for (int frame = 0; frame < 200; frame++) window.vsync();
    for (Scroll scroll : scrolls)
      if (scroll.attached && scroll.coast != null)
        throw new AssertionError("seed " + seed + ": a fling stands still at " + scroll.place);
    if (!View.callbacks.isEmpty())
      throw new AssertionError("seed " + seed + ": frames go on once every scroll rests");
  }

  private record Coast(long lasts, LongToDoubleFunction path) {
    int at(long elapsed) {
      return (int) Math.round(path.applyAsDouble(Math.max(0, Math.min(elapsed, lasts))));
    }
  }

  /** Where One's frame runs among what else a window asked for, once it is asked for again. */
  private enum Turn { AS_FIRST_ASKED, BEHIND_THE_LAST }

  /** The window's frames: what was asked for runs in the order it was asked, then what is invalid is drawn. */
  private static final class Window {
    private final List<Scroll> scrolls = new ArrayList<>();
    private final Runnable frame = this::frame;
    private final Turn turn;
    private final PeachScrollSteps steps;
    private boolean stepping;

    Window(Turn turn, boolean stepped) {
      View.reset();
      this.turn = turn;
      steps = stepped ? new PeachScrollSteps(this::requestFrame) : null;
    }

    Scroll scroll() {
      Scroll scroll = new Scroll(steps);
      scrolls.add(scroll);
      return scroll;
    }

    // one asked for within a frame's turn is served by that frame, as in PeachHostLoop
    void requestFrame() {
      if (stepping) return;
      if (turn == Turn.BEHIND_THE_LAST) View.callbacks.remove(frame);
      if (!View.callbacks.contains(frame)) View.callbacks.add(frame);
    }

    private void frame() {
      stepping = true;
      boolean goesOn = steps != null && steps.step();
      stepping = false;
      for (Scroll scroll : scrolls) scroll.placed = scroll.place;
      if (goesOn) requestFrame();
    }

    void vsync() {
      AnimationUtils.now += REFRESH;
      List<Runnable> due = new ArrayList<>(View.callbacks);
      View.callbacks.clear();
      for (Scroll scroll : scrolls) scroll.asked = 0;
      for (Runnable callback : due) callback.run();
      for (Scroll scroll : scrolls) {
        if (scroll.draw()) scroll.shown = scroll.place;
        if (!scroll.attached && scroll.asked > 0) throw new AssertionError("a scroll view that left goes on");
        if (steps == null || !scroll.attached) continue;
        if (scroll.shown != scroll.placed)
          throw new AssertionError("a picture shows the scroll at " + scroll.shown
              + " and what follows it at " + scroll.placed);
        if (scroll.asked > 1)
          throw new AssertionError("the scroller is asked for " + scroll.asked + " steps in a frame");
      }
    }
  }

  /** Android's scroll view as PeachMount has it: its own step asks to go on whether it moved the view or not. */
  private static final class Scroll extends View {
    private final PeachScrollSteps steps;
    private final PeachScrollSteps.Once once = new PeachScrollSteps.Once();
    private long began;
    Coast coast;
    int place, placed, shown, asked;

    Scroll(PeachScrollSteps steps) { this.steps = steps; }

    void fling(Coast next, int before) {
      coast = next;
      began = AnimationUtils.now + REFRESH - before;
      postInvalidateOnAnimation();
    }

    @Override public void computeScroll() {
      if (steps != null && !once.now()) return;
      if (coast == null) return;
      asked++;
      long elapsed = AnimationUtils.now - began;
      place = coast.at(elapsed);
      if (elapsed > coast.lasts()) coast = null;
      postInvalidateOnAnimation();
    }

    @Override public void postInvalidateOnAnimation() {
      super.postInvalidateOnAnimation();
      if (steps != null) steps.goesOn(this);
    }
  }
}
