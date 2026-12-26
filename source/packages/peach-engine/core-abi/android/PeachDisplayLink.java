package dev.peach.core;

import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.view.Choreographer;

// the display's next frame, with the time of its vsync and, from Android 13, the time its picture is to be ready by
// and the one it is to be shown at. times are ms of the vsync's clock
final class PeachDisplayLink {
  interface Frame { void render(double vsync, double deadline, double shown); }

  // asynchronous as Choreographer's own delay is, which no pending traversal holds back
  private final Handler handler = Handler.createAsync(Looper.getMainLooper());
  private final Runnable post = this::post;
  private final Choreographer.FrameCallback untimed;
  private final Choreographer.VsyncCallback timed;

  PeachDisplayLink(Frame frame) {
    untimed = vsync -> frame.render(vsync / 1_000_000.0, Double.NaN, Double.NaN);
    timed = Build.VERSION.SDK_INT < 33 ? null : data -> frame.render(data.getFrameTimeNanos() / 1_000_000.0,
        data.getPreferredFrameTimeline().getDeadlineNanos() / 1_000_000.0,
        data.getPreferredFrameTimeline().getExpectedPresentationTimeNanos() / 1_000_000.0);
  }

  // the first frame past the delay, in ms
  void schedule(double delay) {
    if (timed == null) Choreographer.getInstance().postFrameCallbackDelayed(untimed, (long) Math.ceil(delay));
    else if (delay == 0) post();
    else handler.postDelayed(post, (long) Math.ceil(delay));
  }

  void cancel() {
    handler.removeCallbacks(post);
    if (timed == null) Choreographer.getInstance().removeFrameCallback(untimed);
    else Choreographer.getInstance().removeVsyncCallback(timed);
  }

  private void post() { Choreographer.getInstance().postVsyncCallback(timed); }
}
