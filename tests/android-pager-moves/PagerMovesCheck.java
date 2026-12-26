package dev.peach.core;

import android.view.View;
import android.view.animation.AnimationUtils;
import java.util.ArrayList;
import java.util.List;
import java.util.Random;

public class PagerMovesCheck {
  private static final int REFRESH = 8;
  private static final int PAGE = 2_000;

  public static void main(String[] args) {
    settles();
    caught();
    placed();
    for (long seed = 0; seed < 5_000; seed++) anyOrder(seed);
    System.out.println("the page hears of a pager's move in the frame that shows it");
  }

  private static void settles() {
    Window window = new Window();
    Pager pager = window.pager();
    for (int moved = 100; moved <= 900; moved += 100) {
      int at = moved;
      window.vsync(() -> pager.drag(at));
    }
    window.vsync(() -> pager.settle(1));
    window.rest(100);
    if (pager.place != PAGE) throw new AssertionError("a pager settles at " + pager.place);
  }

  private static void caught() {
    Window window = new Window();
    Pager pager = window.pager();
    window.vsync(() -> pager.settle(1));
    for (int frame = 0; frame < 10; frame++) window.vsync(() -> {});
    window.vsync(() -> pager.drag(700));
    window.vsync(() -> pager.settle(0));
    window.rest(100);
    if (pager.place != 0) throw new AssertionError("a pager caught as it settles rests at " + pager.place);
  }

  // a script's command reaches the view as one's frame mounts, whose picture shows it already
  private static void placed() {
    Window window = new Window();
    Pager pager = window.pager();
    window.mounts = () -> pager.put(3);
    window.requestFrame();
    window.trails = true;
    window.vsync(() -> {});
    window.trails = false;
    window.rest(3);
  }

  private static void anyOrder(long seed) {
    Random random = new Random(seed);
    Window window = new Window();
    Pager[] pagers = {window.pager(), window.pager()};
    for (int step = 0; step < 200; step++) {
      Pager pager = pagers[random.nextInt(2)];
      int turn = random.nextInt(12);
      if (random.nextInt(10) == 0) window.animating = !window.animating;
      if (random.nextInt(6) == 0) pager.report("layout");
      if (random.nextInt(8) == 0) window.answers = pager;
      if (random.nextInt(4) == 0) window.requestFrame();
      window.vsync(() -> {
        if (turn < 3) pager.drag(random.nextInt(3 * PAGE));
        else if (turn == 3) pager.settle(random.nextInt(4));
      });
    }
    window.animating = false;
    window.answers = null;
    window.rest(200);
  }

  /** The window's frames: input, then what was asked for in the order it was asked, then the draw, then what was posted. */
  private static final class Window {
    private final List<Pager> pagers = new ArrayList<>();
    private final List<Runnable> posted = new ArrayList<>();
    private final List<String> sent = new ArrayList<>(), heard = new ArrayList<>();
    private final Runnable frame = this::frame;
    private final PeachScrollSteps steps = new PeachScrollSteps(this::requestFrame);
    private final PeachContainerEvents events = new PeachContainerEvents(posted::add, this::hears, this::requestFrame);
    private boolean framing, moved;
    boolean animating, trails;
    Runnable mounts;
    Pager answers;

    Window() { View.reset(); }

    Pager pager() {
      Pager pager = new Pager(this, pagers.size());
      pagers.add(pager);
      return pager;
    }

    void send(int node, String name, int place) {
      sent.add(node + name + place);
      events.send(node, name, Integer.toString(place));
    }

    void containerMoved() {
      moved = true;
      requestFrame();
    }

    private void hears(long node, String name, String payload, boolean inFrame) {
      if (inFrame != framing) throw new AssertionError("the runtime is given a turn within a frame's own");
      heard.add(node + name + payload);
      if (name.equals("scroll")) pagers.get((int) node).follower = Integer.parseInt(payload);
      Pager next = answers;
      answers = null;
      if (next != null) next.report("answer");
    }

    // one asked for within a frame's turn is served by that frame, as in PeachHostLoop
    void requestFrame() {
      if (!framing && !View.callbacks.contains(frame)) View.callbacks.add(frame);
    }

    // as PeachActivity does for a view that glides
    void glideGoesOn(View view) {
      steps.goesOn(view);
      if (!framing && View.callbacks.remove(frame)) View.callbacks.add(frame);
    }

    private void frame() {
      framing = true;
      boolean goesOn = steps.step();
      if (moved) {
        moved = false;
        events.deliver(true);
      }
      framing = false;
      if (mounts != null) {
        mounts.run();
        mounts = null;
      }
      if (goesOn || animating) requestFrame();
    }

    void vsync(Runnable input) {
      AnimationUtils.now += REFRESH;
      input.run();
      List<Runnable> due = new ArrayList<>(View.callbacks);
      View.callbacks.clear();
      for (Runnable callback : due) callback.run();
      for (Pager pager : pagers) {
        pager.draw();
        if (!trails && pager.follower != pager.place)
          throw new AssertionError("a picture shows the pages at " + pager.place + " and what follows them at " + pager.follower);
      }
      List<Runnable> messages = new ArrayList<>(posted);
      posted.clear();
      for (Runnable message : messages) message.run();
    }

    void rest(int frames) {
      for (int at = 0; at < frames; at++) vsync(() -> {});
      if (!heard.equals(sent)) throw new AssertionError("the page hears " + heard + " of " + sent);
      if (!View.callbacks.isEmpty() || !posted.isEmpty())
        throw new AssertionError("frames go on once every pager rests");
    }
  }

  /** Android's pager as One's host has it: what settles it moves the pages, then asks for its next step. */
  private static final class Pager extends View {
    private static final int LASTS = 300;
    private final Window window;
    private final int node;
    private final Runnable flinger = this::step;
    private boolean settling, started;
    private long began;
    private int from, to;
    int place, follower;

    Pager(Window window, int node) {
      this.window = window;
      this.node = node;
    }

    void report(String name) { window.send(node, name, place); }

    void drag(int next) {
      settling = false;
      View.callbacks.remove(flinger);
      moveTo(next);
    }

    // the first step only looks for the page
    void settle(int page) {
      settling = false;
      started = false;
      from = place;
      to = page * PAGE;
      View.callbacks.remove(flinger);
      View.callbacks.add(flinger);
    }

    void put(int page) {
      place = page * PAGE;
      scrolled();
    }

    private void moveTo(int next) {
      if (next == place) return;
      place = next;
      scrolled();
    }

    private void scrolled() {
      report("scroll");
      window.containerMoved();
    }

    private void step() {
      if (!started) {
        started = settling = true;
        began = AnimationUtils.now;
        report("settling");
        invalidate();
        View.callbacks.add(flinger);
        return;
      }
      double part = Math.min(1, (AnimationUtils.now - began) / (double) LASTS);
      moveTo(from + (int) Math.round((to - from) * (1 - Math.pow(1 - part, 5))));
      if (part < 1) {
        View.callbacks.add(flinger);
        return;
      }
      settling = false;
      scrolled();
      report("idle");
    }

    @Override public void computeScroll() {
      if (settling) window.glideGoesOn(this);
    }
  }
}
