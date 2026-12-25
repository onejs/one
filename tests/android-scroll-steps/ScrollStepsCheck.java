package dev.peach.core;

import android.view.View;
import android.view.animation.AnimationUtils;
import java.util.ArrayList;
import java.util.List;
import java.util.Random;
import java.util.function.BiConsumer;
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
      rests("a glide to a page", FLING, Scroll::glide, turn);
      rests("a glide of a single frame", SHORT, Scroll::glide, turn);
      held(turn);
    }
    for (long seed = 0; seed < 5_000; seed++) anyOrder(seed);
    System.out.println("a coast steps before the frame that shows it, and comes to its rest");
  }

  // began so many ms before the first frame that may show it
  private static void rests(String what, Coast coast, int before, Turn turn) {
    rests(what, coast, (scroll, next) -> scroll.fling(next, before), turn);
  }

  private static void rests(String what, Coast coast, BiConsumer<Scroll, Coast> begin, Turn turn) {
    int alone = frames(new Window(turn, false), coast, begin, what);
    int stepped = frames(new Window(turn, true), coast, begin, what);
    if (stepped != alone)
      throw new AssertionError(what + " rests after " + stepped + " frames, where Android's own takes " + alone);
  }

  private static int frames(Window window, Coast coast, BiConsumer<Scroll, Coast> begin, String what) {
    Scroll scroll = window.scroll();
    window.requestFrame();
    begin.accept(scroll, coast);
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

  // a finger keeps the list past its edge, which android draws again at every refresh
  private static void held(Turn turn) {
    Window window = new Window(turn, true);
    Scroll scroll = window.scroll();
    scroll.stretch(true);
    for (int frame = 0; frame < 100; frame++) window.vsync();
    if (window.frames != 0)
      throw new AssertionError("a list held past its edge asks for " + window.frames + " of One's frames in 100");
    scroll.fling(FLING, 0);
    while (scroll.coast != null) window.vsync();
    if (scroll.place != FLING.at(FLING.lasts()))
      throw new AssertionError("a fling off a stretched edge stands still at " + scroll.place);
  }

  // two views flung or turned to a page again as they move, until one of them leaves the window
  private static void anyOrder(long seed) {
    Random random = new Random(seed);
    Window window = new Window(Turn.values()[random.nextInt(2)], true);
    Scroll[] scrolls = {window.scroll(), window.scroll()};
    Coast[] coasts = {FLING, PAST_THE_EDGE, SHORT};
    for (int step = 0; step < 200; step++) {
      Scroll scroll = scrolls[random.nextInt(2)];
      if (random.nextInt(12) == 0) scroll.fling(coasts[random.nextInt(3)], random.nextInt(REFRESH));
      if (random.nextInt(12) == 0) scroll.glide(coasts[random.nextInt(3)]);
      if (random.nextInt(4) == 0) window.requestFrame();
      if (random.nextInt(20) == 0) scroll.stretch(random.nextBoolean());
      if (random.nextInt(400) == 0) scroll.attached = false;
      window.vsync();
    }
    for (Scroll scroll : scrolls) scroll.stretch(false);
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
    int frames;

    Window(Turn turn, boolean stepped) {
      View.reset();
      this.turn = turn;
      steps = stepped ? new PeachScrollSteps(this::requestFrame) : null;
    }

    Scroll scroll() {
      Scroll scroll = new Scroll(steps, this::requestFrame, this::putFrameBehind);
      scrolls.add(scroll);
      return scroll;
    }

    // one asked for within a frame's turn is served by that frame, as in PeachHostLoop
    void requestFrame() {
      if (stepping) return;
      if (turn == Turn.BEHIND_THE_LAST) View.callbacks.remove(frame);
      if (!View.callbacks.contains(frame)) View.callbacks.add(frame);
    }

    // as PeachReactActivity does for a view that glides
    private void putFrameBehind() {
      if (!stepping && View.callbacks.remove(frame)) View.callbacks.add(frame);
    }

    private void frame() {
      frames++;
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

  /**
   * Android's scroll view as One's hosts have it: its own step asks to go on whether it moved the view or not. React
   * Native's glides to a page by an animator, which asks for its next frame once it moved the view.
   */
  private static final class Scroll extends View {
    private final PeachScrollSteps steps;
    private final PeachScrollSteps.Once once = new PeachScrollSteps.Once();
    private final Runnable report, putFrameBehind;
    private final Runnable animator = this::animate;
    private long began;
    private int from;
    private boolean gliding, stretched, drawing;
    Coast coast;
    int place, placed, shown, asked;

    Scroll(PeachScrollSteps steps, Runnable report, Runnable putFrameBehind) {
      this.steps = steps;
      this.report = report;
      this.putFrameBehind = putFrameBehind;
    }

    void glide(Coast next) {
      coast = next;
      gliding = true;
      from = place;
      began = AnimationUtils.now + REFRESH;
      View.callbacks.remove(animator);
      View.callbacks.add(animator);
      invalidate();
    }

    void stretch(boolean next) {
      stretched = next;
      invalidate();
    }

    @Override protected void drawEdges() {
      drawing = true;
      if (stretched) postInvalidateOnAnimation();
      drawing = false;
    }

    private void animate() {
      if (!gliding) return;
      long elapsed = AnimationUtils.now - began;
      int moved = from + coast.at(elapsed);
      if (moved != place) {
        place = moved;
        report.run();
        postInvalidateOnAnimation();
      }
      gliding = elapsed < coast.lasts();
      if (gliding) View.callbacks.add(animator);
      else coast = null;
    }

    void fling(Coast next, int before) {
      gliding = false;
      coast = next;
      began = AnimationUtils.now + REFRESH - before;
      postInvalidateOnAnimation();
    }

    @Override public void computeScroll() {
      if (steps != null && gliding) {
        steps.goesOn(this);
        putFrameBehind.run();
      }
      if (steps != null && !once.now()) return;
      if (coast == null || gliding) return;
      asked++;
      long elapsed = AnimationUtils.now - began;
      place = coast.at(elapsed);
      if (elapsed > coast.lasts()) coast = null;
      postInvalidateOnAnimation();
    }

    @Override public void postInvalidateOnAnimation() {
      super.postInvalidateOnAnimation();
      if (steps != null && !drawing) steps.goesOn(this);
    }
  }
}
