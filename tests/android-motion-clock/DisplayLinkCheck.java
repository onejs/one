package dev.peach.core;

import android.os.Build;
import android.os.Handler;
import android.view.Choreographer;
import java.util.ArrayList;
import java.util.List;

public class DisplayLinkCheck {
  private static final long REFRESH = 8;
  private record Frame(double vsync, double shown) {}

  private static final List<Frame> frames = new ArrayList<>();

  public static void main(String[] args) {
    // a frame is told when its picture is to be shown from 33 on
    for (int sdk : new int[] {31, 32, 33, 36}) {
      Build.VERSION.SDK_INT = sdk;
      PeachDisplayLink link = new PeachDisplayLink((vsync, shown) -> frames.add(new Frame(vsync, shown)));
      link.schedule(0);
      expect(sdk, "a frame asked for", 1, REFRESH);
      expect(sdk, "another frame", 0, 5 * REFRESH);

      long asked = Handler.now;
      link.schedule(20.5);
      // 21 ms on, so the vsync at 24
      expect(sdk, "a frame asked for in 20.5 ms", 1, 24);
      if (Handler.now != asked + 24) throw new AssertionError("API " + sdk + ": it came " + (Handler.now - asked) + " ms on");

      link.schedule(0);
      link.cancel();
      expect(sdk, "a frame no longer wanted", 0, 5 * REFRESH);
      link.schedule(20);
      link.cancel();
      expect(sdk, "a delayed frame no longer wanted", 0, 5 * REFRESH);
      link.schedule(20);
      refresh(2);
      Handler.runUntil(Handler.now + 5);
      link.cancel();
      expect(sdk, "a delayed frame no longer wanted by its vsync", 0, 5 * REFRESH);
    }
    System.out.println("a PeachDisplayLink gives each frame asked for once, and from Android 13 the time its picture is shown at");
  }

  // refreshes the display until as many frames came as are expected, or the time is over
  private static void expect(int sdk, String what, int count, long within) {
    frames.clear();
    for (long waited = 0; waited < within && frames.size() < Math.max(count, 1); waited += REFRESH) refresh(1);
    if (frames.size() != count) throw new AssertionError("API " + sdk + ": " + what + " came " + frames.size() + " times, expected " + count);
    for (Frame frame : frames) {
      double shown = sdk >= 33 ? Handler.now + 2 * REFRESH : Double.NaN;
      if (frame.vsync != Handler.now || Double.compare(frame.shown, shown) != 0)
        throw new AssertionError("API " + sdk + ": " + what + " got " + frame + ", expected " + new Frame(Handler.now, shown));
    }
  }

  private static void refresh(int times) {
    for (int time = 0; time < times; time++) {
      long vsync = (Handler.now / REFRESH + 1) * REFRESH;
      Handler.runUntil(vsync);
      Choreographer.getInstance().vsync(vsync * 1_000_000, (vsync + 2 * REFRESH) * 1_000_000);
    }
  }
}
