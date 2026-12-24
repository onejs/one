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
  private final Runnable onMoved;
  // ms until the core needs a frame, NaN while it needs none
  private volatile double delay = Double.NaN;
  private boolean visible, held, running;

  // frame takes the display time in ns; onMoved fires when a frame wants the next at the next vsync
  PeachFrameLoop(LongConsumer frame, Runnable onMoved) {
    this.frame = frame;
    this.onMoved = onMoved;
  }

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

  // the frames asked for between the two wait
  void hold() {
    held = true;
    arm();
  }

  void release() {
    held = false;
    arm();
  }

  void runNow(long time) { run(time); }

  void close() {
    visible = false;
    delay = Double.NaN;
    Choreographer.getInstance().removeFrameCallback(callback);
    main.removeCallbacksAndMessages(null);
  }

  private void arm() {
    if (running) return;
    Choreographer choreographer = Choreographer.getInstance();
    choreographer.removeFrameCallback(callback);
    if (visible && !held && !Double.isNaN(delay))
      choreographer.postFrameCallbackDelayed(callback, (long) Math.ceil(delay));
  }

  private void run(long time) {
    running = true;
    try {
      frame.accept(time);
    } finally {
      running = false;
      if (visible && delay == 0 && onMoved != null) onMoved.run();
      arm();
    }
  }
}
