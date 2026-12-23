package dev.peach.core;

import android.os.Handler;
import android.os.Looper;
import android.view.Choreographer;
import java.util.function.LongConsumer;

// the app's one display callback. it runs when the core asks for a frame, and only while the window
// shows: Choreographer answers a stopped activity too, whose window draws nothing a frame makes
final class PeachFrameLoop {
  private final Handler main = new Handler(Looper.getMainLooper());
  private final Choreographer.FrameCallback callback = this::run;
  private final LongConsumer frame;
  // ms until the core needs a frame, NaN while it needs none
  private volatile double delay = Double.NaN;
  private boolean visible, running;

  // frame takes the display time in ns
  PeachFrameLoop(LongConsumer frame) { this.frame = frame; }

  // from any thread
  void schedule(double next) {
    delay = next;
    if (Looper.myLooper() == Looper.getMainLooper()) arm();
    else main.post(this::arm);
  }

  void setVisible(boolean next) {
    visible = next;
    arm();
  }

  private void arm() {
    if (running) return;
    Choreographer choreographer = Choreographer.getInstance();
    choreographer.removeFrameCallback(callback);
    if (visible && !Double.isNaN(delay))
      choreographer.postFrameCallbackDelayed(callback, (long) Math.ceil(delay));
  }

  // called by the display, and once by the layout that draws the app's first frame
  void run(long time) {
    running = true;
    try {
      frame.accept(time);
    } finally {
      running = false;
      arm();
    }
  }
}
