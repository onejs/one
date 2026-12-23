package dev.peach.core;

import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.view.Choreographer;
import java.util.Random;

public class FrameLoopCheck {
  private static final int VSYNCS = 12;
  private static final long REFRESH = 8;

  public static void main(String[] args) {
    // from 33 on the loop hears each frame's picture's time, by another of Choreographer's callbacks
    for (int sdk : new int[] {32, 33}) {
      Build.VERSION.SDK_INT = sdk;
      asked();
      firstFrame();
      behindAnotherApp();
      held();
      fromAnotherThread();
      closed();
      for (long seed = 0; seed < 2_000; seed++) anyOrder(seed);
    }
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

  // the activity draws its first frame in a layout, after its runtime asked for one
  private static void firstFrame() {
    App app = new App();
    app.loop.setVisible(true);
    app.loop.schedule(0);
    app.draw();
    expect("first frames", "1", Integer.toString(app.frames));
    expect("the frame asked for before it", "............", app.vsyncs());
    app.next = 0;
    app.draw();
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
    app.next = Double.NaN;
    app.loop.setVisible(true);
    expect("the frame it asked for, once the window shows again", "f...........", app.vsyncs());
  }

  // a skin change keeps the window's last picture until it is copied
  private static void held() {
    App app = new App();
    app.loop.setVisible(true);
    app.next = 0;
    app.loop.hold();
    app.loop.schedule(0);
    expect("an animation while the last picture is held", "............", app.vsyncs());
    app.loop.release();
    expect("an animation once it is let go", "ffffffffffff", app.vsyncs());
  }

  private static void fromAnotherThread() {
    App app = new App();
    app.loop.setVisible(true);
    Looper.onMainThread = false;
    app.loop.schedule(0);
    Looper.onMainThread = true;
    app.vsync();
    expect("a frame another thread asked for", "1", Integer.toString(app.frames));
    expect("another one", "............", app.vsyncs());
  }

  private static void closed() {
    App app = new App();
    app.loop.setVisible(true);
    app.next = 0;
    app.loop.schedule(0);
    app.vsync();
    app.loop.close();
    expect("an animation of a closed activity", "............", app.vsyncs());
  }

  // whatever comes in whatever order, a vsync runs the frame when the window shows and it is due, and once
  private static void anyOrder(long seed) {
    Random random = new Random(seed);
    App app = new App();
    boolean visible = false, held = false;
    double due = Double.NaN;
    for (int step = 0; step < 60; step++) {
      switch (random.nextInt(5)) {
        case 0:
          visible = random.nextBoolean();
          app.loop.setVisible(visible);
          // the wait starts again once the window can show the frame
          if (!Double.isNaN(due)) due = Handler.now + app.asked;
          break;
        case 1:
          held = random.nextBoolean();
          if (held) app.loop.hold();
          else app.loop.release();
          if (!Double.isNaN(due)) due = Handler.now + app.asked;
          break;
        case 2:
          app.asked = random.nextInt(3) == 0 ? Double.NaN : random.nextInt(3) * 10;
          app.loop.schedule(app.asked);
          due = Handler.now + app.asked;
          break;
        default:
          app.next = random.nextInt(3) == 0 ? 0 : Double.NaN;
          boolean expected = visible && !held && due <= Handler.now + REFRESH;
          int before = app.frames;
          app.vsync();
          if (app.frames - before != (expected ? 1 : 0))
            throw new AssertionError("API " + Build.VERSION.SDK_INT + ", seed " + seed + ", step " + step + ": "
                + (app.frames - before) + " frames at a vsync, expected " + (expected ? 1 : 0));
          if (expected) {
            app.asked = app.next;
            due = Handler.now + app.next;
          }
      }
    }
  }

  // the core's side: a frame asks for the next one, as animations and requestAnimationFrame do
  private static final class App {
    final PeachFrameLoop loop = new PeachFrameLoop(this::frame, null);
    double next = Double.NaN, asked = Double.NaN;
    int frames;
    private boolean drawing;

    App() {
      Choreographer.reset();
      Handler.reset();
    }

    private void frame(double vsync, double shown) {
      double expected = drawing || Build.VERSION.SDK_INT < 33 ? Double.NaN : Handler.now + 2 * REFRESH;
      if (vsync != Handler.now || Double.compare(shown, expected) != 0)
        throw new AssertionError("API " + Build.VERSION.SDK_INT + ": a frame at " + Handler.now + " ms is given " + vsync
            + " and its picture " + shown + ", expected " + expected);
      frames++;
      loop.schedule(next);
    }

    void draw() {
      drawing = true;
      loop.runNow(Handler.now * 1_000_000);
      drawing = false;
    }

    void vsync() {
      long vsync = Handler.now + REFRESH;
      Handler.runUntil(vsync);
      Choreographer.getInstance().vsync(vsync * 1_000_000, (vsync + 2 * REFRESH) * 1_000_000);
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
    if (!expected.equals(actual))
      throw new AssertionError("API " + Build.VERSION.SDK_INT + ": " + what + ": " + actual + ", expected " + expected);
  }
}
