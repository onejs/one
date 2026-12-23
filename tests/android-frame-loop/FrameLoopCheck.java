package dev.peach.core;

import android.os.Handler;
import android.os.Looper;
import android.view.Choreographer;
import java.util.Random;

public class FrameLoopCheck {
  private static final int VSYNCS = 12, VSYNC_MS = 8;

  public static void main(String[] args) {
    asked();
    firstFrame();
    behindAnotherApp();
    fromAnotherThread();
    for (long seed = 0; seed < 2_000; seed++) anyOrder(seed);
    System.out.println("the app draws a frame it is asked for once, and none its window cannot show");
  }

  private static void asked() {
    App app = new App();
    app.loop.setVisible(true);
    expect("frames nobody asked for", "............", app.vsyncs());
    app.loop.schedule(0);
    expect("a frame asked for once", "f...........", app.vsyncs());
    app.loop.schedule(20);
    expect("a frame due in 20 ms", "..f.........", app.vsyncs());
    app.loop.schedule(20);
    app.loop.schedule(0);
    expect("a frame asked for sooner than the one due", "f...........", app.vsyncs());
    app.loop.schedule(20);
    app.loop.schedule(Double.NaN);
    expect("a frame no longer needed", "............", app.vsyncs());
    app.next = 0;
    app.loop.schedule(0);
    expect("an animation", "ffffffffffff", app.vsyncs());
  }

  // the activity runs its first frame without a vsync, after its runtime asked for one
  private static void firstFrame() {
    App app = new App();
    app.loop.setVisible(true);
    app.loop.schedule(0);
    app.loop.run(0);
    expect("first frames", "1", Integer.toString(app.frames));
    expect("the frame asked for before it", "............", app.vsyncs());
    app.next = 0;
    app.loop.run(app.time * 1_000_000);
    expect("an animation that begins with it", "ffffffffffff", app.vsyncs());
  }

  private static void behindAnotherApp() {
    App app = new App();
    app.loop.schedule(0);
    expect("frames before the window shows", "............", app.vsyncs());
    app.next = 0;
    app.loop.setVisible(true);
    expect("an animation once it shows", "ffffffffffff", app.vsyncs());
    app.loop.setVisible(false);
    expect("an animation behind another app", "............", app.vsyncs());
    app.loop.schedule(0);
    expect("a frame asked for behind another app", "............", app.vsyncs());
    app.next = Double.NaN;
    app.loop.setVisible(true);
    expect("that frame once the window shows again", "f...........", app.vsyncs());
    app.loop.setVisible(false);
    app.loop.setVisible(true);
    expect("a still app shown again", "............", app.vsyncs());
  }

  private static void fromAnotherThread() {
    App app = new App();
    app.loop.setVisible(true);
    Looper.onMainThread = false;
    app.loop.schedule(0);
    Looper.onMainThread = true;
    expect("a frame before the main thread heard", "............", app.vsyncs());
    Handler.runMessages();
    expect("a frame another thread asked for", "f...........", app.vsyncs());
  }

  // whatever comes in whatever order, a vsync runs the frame when the window shows and it is due, and once
  private static void anyOrder(long seed) {
    Random random = new Random(seed);
    App app = new App();
    boolean visible = false;
    double due = Double.NaN;
    for (int step = 0; step < 60; step++) {
      switch (random.nextInt(4)) {
        case 0:
          visible = random.nextBoolean();
          app.loop.setVisible(visible);
          // the wait starts again once the window can show the frame
          if (!Double.isNaN(due)) due = app.time + app.asked;
          break;
        case 1:
          app.asked = random.nextInt(3) == 0 ? Double.NaN : random.nextInt(3) * 10;
          app.loop.schedule(app.asked);
          due = app.time + app.asked;
          break;
        default:
          app.next = random.nextInt(3) == 0 ? 0 : Double.NaN;
          boolean expected = visible && due <= app.time + VSYNC_MS;
          int before = app.frames;
          app.vsync();
          if (app.frames - before != (expected ? 1 : 0))
            throw new AssertionError("seed " + seed + ", step " + step + ": " + (app.frames - before)
                + " frames at a vsync, expected " + (expected ? 1 : 0));
          if (expected) {
            app.asked = app.next;
            due = app.time + app.next;
          }
      }
    }
  }

  // the core's side: a frame asks for the next one, as animations and requestAnimationFrame do
  private static final class App {
    final PeachFrameLoop loop = new PeachFrameLoop(this::frame);
    double next = Double.NaN, asked = Double.NaN;
    long time;
    int frames;

    App() { Choreographer.reset(); }

    private void frame(long nanos) {
      if (nanos != time * 1_000_000) throw new AssertionError("a frame is given another time than its vsync's");
      frames++;
      loop.schedule(next);
    }

    void vsync() {
      time += VSYNC_MS;
      Choreographer.getInstance().vsync(time);
    }

    // f for each vsync that ran a frame
    String vsyncs() {
      StringBuilder ran = new StringBuilder();
      for (int vsync = 0; vsync < VSYNCS; vsync++) {
        int before = frames;
        vsync();
        ran.append(frames == before ? "." : "f".repeat(frames - before));
      }
      return ran.toString();
    }
  }

  private static void expect(String what, String expected, String actual) {
    if (!expected.equals(actual)) throw new AssertionError(what + ": " + actual + ", expected " + expected);
  }
}
