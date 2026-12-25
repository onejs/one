package dev.peach.core;

import android.os.Handler;
import android.os.Looper;
import android.os.Phone;
import android.view.Choreographer;
import android.view.SurfaceControl;
import android.view.View;
import java.util.ArrayList;
import java.util.List;

public class LateFramesCheck {
  public static void main(String[] args) {
    onTime();
    lateFrame(15, 1);
    lateFrame(24, 2);
    lateFramesInARow();
    everyFrameLate(20);
    everyFrameLate(40);
    measuredFrameThatDrawsNothing();
    restWhileMeasured();
    hiddenWhileMeasured();
    System.out.println("after a late frame the display's line is as long as before, and no picture is lost");
  }

  private static void onTime() {
    App app = new App();
    app.loop.schedule(0);
    Phone.runUntil(300);
    app.beganEveryRefresh(10, 290);
    app.tookEveryRefresh(20);
    equal(app.asked(), 0, "measures of an app on time");
  }

  // the third frame keeps the main thread for 34 ms, and the render thread for so long after
  private static void lateFrame(long draws, int surplus) {
    App app = new App();
    app.works = at -> at == 30 ? 34 : 1;
    app.draws = at -> at == 30 ? draws : 3;
    app.loop.schedule(0);
    Phone.runUntil(400);
    equal(app.pictures.get(5).surplus(), surplus, "refreshes a picture stands too long behind the late one");
    equal(app.last().surplus(), 0, "refreshes the last picture stands too long");
    equal(app.asked(), 1, "measures after a late frame");
    equal(app.begun.size(), 3 + (390 - 70) / 10 + 1 - surplus, "frames begun");
    app.tookEveryRefresh(app.pictures.get(2).taken());
  }

  private static void lateFramesInARow() {
    App app = new App();
    app.works = at -> at >= 30 && at <= 150 ? 34 : 1;
    app.draws = at -> at >= 30 && at <= 150 ? 15 : 3;
    app.loop.schedule(0);
    Phone.runUntil(500);
    equal(app.begun.subList(0, 9), List.of(10L, 20L, 30L, 70L, 110L, 150L, 190L, 200L, 210L), "frames around four late ones");
    equal(app.last().surplus(), 0, "refreshes the last picture stands too long");
    equal(app.asked(), 1, "measures after four late frames");
    app.tookEveryRefresh(app.pictures.get(5).taken());
  }

  private static void everyFrameLate(long works) {
    App app = new App();
    app.works = at -> works + 1;
    app.draws = at -> 8;
    app.loop.schedule(0);
    Phone.runUntil(1000);
    equal(app.asked(), 0, "measures of an app whose every frame is late");
    for (int at = 1; at < app.begun.size(); at++)
      equal(app.begun.get(at) - app.begun.get(at - 1), works + 10, "ms between two of its frames");
  }

  private static void measuredFrameThatDrawsNothing() {
    App app = new App();
    app.works = at -> at == 30 ? 34 : 1;
    app.draws = at -> at == 30 ? 15 : at == 90 ? NOTHING : 3;
    app.loop.schedule(0);
    Phone.runUntil(300);
    equal(app.asked(), 1, "measures after a late frame");
    app.beganEveryRefresh(70, 290);
  }

  private static void restWhileMeasured() {
    App app = new App();
    app.works = at -> at == 30 ? 34 : 1;
    app.draws = at -> at == 30 ? 15 : 3;
    app.rests = at -> at == 100;
    app.loop.schedule(0);
    Phone.runUntil(505);
    equal(app.begun.get(app.begun.size() - 1), 100L, "the frame before the rest");
    app.loop.schedule(0);
    Phone.runUntil(600);
    app.beganEveryRefresh(510, 590);
  }

  private static void hiddenWhileMeasured() {
    App app = new App();
    app.works = at -> at == 30 ? 34 : 1;
    app.draws = at -> at == 30 ? 15 : 3;
    app.loop.schedule(0);
    Phone.runUntil(105);
    app.loop.setVisible(false);
    app.loop.setVisible(true);
    Phone.runUntil(300);
    app.beganEveryRefresh(70, 290);
  }

  private static final long NOTHING = -1;

  private interface Milliseconds { long at(long begun); }
  private interface Answer { boolean at(long begun); }
  // when the display was to take a picture and when it did
  private record Picture(long deadline, long taken) {
    int surplus() { return (int) ((taken - deadline) / Phone.REFRESH); }
  }

  // an app that asks for a frame at every refresh, its render thread and the display behind it
  private static final class App {
    final View window = new View();
    final List<Long> begun = new ArrayList<>();
    final List<Picture> pictures = new ArrayList<>();
    // ms the main thread works on the frame begun then, and the render thread after it
    Milliseconds works = at -> 1, draws = at -> 3;
    Answer rests = at -> false;
    final PeachFrameLoop loop;
    private final Handler main = new Handler(Looper.getMainLooper());
    private long rendered;
    private boolean drawsNext;

    App() {
      Phone.reset();
      Choreographer.traversal = this::draw;
      loop = new PeachFrameLoop(() -> window, () -> Phone.REFRESH, this::frame, null);
      loop.setVisible(true);
    }

    int asked() { return window.getRootSurfaceControl().asked; }
    Picture last() { return pictures.get(pictures.size() - 1); }

    void beganEveryRefresh(long from, long to) {
      List<Long> expected = new ArrayList<>();
      for (long at = from; at <= to; at += Phone.REFRESH) expected.add(at);
      equal(begun.stream().filter(at -> at >= from).toList(), expected, "frames begun from " + from);
    }

    // the display has a new picture at each refresh from then on
    void tookEveryRefresh(long from) {
      long next = from;
      for (Picture picture : pictures) {
        if (picture.taken < from) continue;
        equal(picture.taken, next, "the next picture");
        next += Phone.REFRESH;
      }
    }

    private void frame(double vsync, double refresh, double shown) {
      long at = Math.round(vsync);
      begun.add(at);
      drawsNext = true;
      Phone.now += works.at(at);
      loop.schedule(rests.at(at) ? Double.NaN : 0);
    }

    // the main thread waits until the render thread has its frame
    private void draw() {
      // the loop may have passed this refresh over
      if (!drawsNext) return;
      drawsNext = false;
      long vsync = begun.get(begun.size() - 1), takes = draws.at(vsync);
      if (takes == NOTHING) return;
      window.getViewTreeObserver().draw();
      Phone.now = Math.max(Phone.now, rendered);
      rendered = Phone.now + takes;
      long ready = (rendered + Phone.REFRESH - 1) / Phone.REFRESH * Phone.REFRESH;
      long taken = pictures.isEmpty() ? ready : Math.max(ready, last().taken + Phone.REFRESH);
      pictures.add(new Picture(vsync + Phone.REFRESH, taken));
      for (SurfaceControl.Transaction each : window.getRootSurfaceControl().draw())
        main.postDelayed(each::commit, taken - Phone.now);
    }
  }

  private static void equal(Object is, Object expected, String what) {
    if (!is.equals(expected)) throw new AssertionError(what + ": " + is + ", expected " + expected);
  }
}
