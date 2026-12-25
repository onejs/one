package dev.peach.core;

import android.os.Handler;
import android.os.Looper;

// the app's one display callback. it runs when the core asks for a frame, and only while the window
// shows: Choreographer answers a stopped activity too, whose window draws nothing a frame makes
final class PeachFrameLoop {
  private final Handler main = new Handler(Looper.getMainLooper());
  private final PeachDisplayLink display = new PeachDisplayLink(this::run);
  private final PeachDisplayLink.Frame frame;
  private final Runnable onMoved;
  // ms until the core needs a frame, NaN while it needs none
  private volatile double delay = Double.NaN;
  private boolean visible, held, running;

  // onMoved fires when a frame wants the next at the next vsync
  PeachFrameLoop(PeachDisplayLink.Frame frame, Runnable onMoved) {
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

  // a frame between two vsyncs, whose picture's time nobody tells. time is in ns
  void runNow(long time) { run(time / 1_000_000.0, Double.NaN); }

  void close() {
    visible = false;
    delay = Double.NaN;
    display.cancel();
    main.removeCallbacksAndMessages(null);
  }

  private void arm() {
    if (running) return;
    display.cancel();
    if (visible && !held && !Double.isNaN(delay)) display.schedule(delay);
  }

  private void run(double vsync, double shown) {
    running = true;
    try {
      frame.render(vsync, shown);
    } finally {
      running = false;
      if (visible && delay == 0 && onMoved != null) onMoved.run();
      arm();
    }
  }
}
