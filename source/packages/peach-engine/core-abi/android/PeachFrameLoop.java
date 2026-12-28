package dev.peach.core;

import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.AttachedSurfaceControl;
import android.view.SurfaceControl;
import android.view.View;
import android.view.ViewTreeObserver;
import android.view.animation.AnimationUtils;
import java.util.function.DoubleSupplier;
import java.util.function.Supplier;

// the app's one display callback. it runs when the core asks for a frame, and only while the window
// shows: Choreographer answers a stopped activity too, whose window draws nothing a frame makes
final class PeachFrameLoop {
  // refresh is ms between two vsyncs
  interface Frame { void render(double vsync, double refresh, double shown); }

  // pictures more than one that a window's buffers let wait
  private static final int LONGEST_LINE = 3;

  private final Handler main = new Handler(Looper.getMainLooper());
  private final PeachDisplayLink display = new PeachDisplayLink(this::onVsync);
  private final Supplier<View> window;
  private final DoubleSupplier refresh;
  private final Frame frame;
  private final Runnable onMoved;
  // ms until the core needs a frame, NaN while it needs none
  private volatile double delay = Double.NaN;
  // ms of the vsync's clock it needs that frame at
  private double requestedAt = Double.NaN;
  private boolean visible, held, running;
  // ms of the vsync's clock the display's next frame was asked for at, NaN while none is
  private double due = Double.NaN;
  private double lastVsync = Double.NaN;
  // frames on time since the last late one or the last rest, each a refresh after the one before
  private int steady;
  // a late frame came, and nobody told since how long the display's line is
  private boolean behind;
  // which answer to measure still counts
  private int measure;
  // refreshes to begin no frame at
  private int surplus;
  private boolean trackingInsets, insetsAfterVsync;
  private long insetTime = -1, callbackTime;
  private Runnable pendingFrame;
  private final Runnable noInsets = () -> finishVsync(false);

  // onMoved fires when a frame wants the next at the next vsync
  PeachFrameLoop(Supplier<View> window, DoubleSupplier refresh, Frame frame, Runnable onMoved) {
    this.window = window;
    this.refresh = refresh;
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
    forgetLine();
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
  void runNow(long time) {
    if (pendingFrame != null) {
      main.removeCallbacks(noInsets);
      pendingFrame = null;
    }
    run(time / 1_000_000.0, Double.NaN, Double.NaN);
  }

  // android applies ime animation steps after display callbacks but before drawing.
  void startInsetsAnimation() {
    trackingInsets = insetsAfterVsync = true;
    scheduleDisplay();
  }

  void onInsetsStep() {
    trackingInsets = true;
    insetTime = AnimationUtils.currentAnimationTimeMillis();
    // a drag produces its step during input, before the display callback.
    if (insetTime == callbackTime || !Double.isNaN(due)) insetsAfterVsync = insetTime == callbackTime;
    if (pendingFrame != null) finishVsync(true);
  }

  boolean insetsMoving() { return trackingInsets; }

  void endInsetsAnimation() {
    trackingInsets = false;
    scheduleDisplay();
  }

  void close() {
    visible = false;
    delay = Double.NaN;
    pendingFrame = null;
    display.cancel();
    main.removeCallbacksAndMessages(null);
  }

  private void arm() {
    requestedAt = SystemClock.uptimeMillis() + delay;
    scheduleDisplay();
  }

  private void scheduleDisplay() {
    if (running || pendingFrame != null) return;
    display.cancel();
    due = Double.NaN;
    if (delay != 0) surplus = 0;
    if (!visible || held) return;
    long now = SystemClock.uptimeMillis();
    double next = trackingInsets ? 0 : Math.max(0, requestedAt - now);
    if (Double.isNaN(next)) return;
    due = now + next;
    display.schedule(next);
  }

  private void onVsync(double vsync, double deadline, double shown) {
    callbackTime = AnimationUtils.currentAnimationTimeMillis();
    if (!trackingInsets || insetTime == callbackTime) {
      run(vsync, deadline, shown);
      return;
    }
    trackingInsets = false;
    pendingFrame = () -> run(vsync, deadline, shown);
    // a stationary finger may leave this refresh without a step.
    if (insetsAfterVsync) main.postAtFrontOfQueue(noInsets);
    else finishVsync(false);
  }

  private void finishVsync(boolean stepped) {
    Runnable render = pendingFrame;
    pendingFrame = null;
    if (stepped) main.removeCallbacks(noInsets);
    if (visible && !held && (stepped || delay == 0 || requestedAt <= callbackTime)) render.run();
    else scheduleDisplay();
  }

  private void run(double vsync, double deadline, double shown) {
    if (surplus > 0 && insetTime != callbackTime) {
      surplus--;
      arm();
      return;
    }
    double interval = refresh.getAsDouble();
    running = true;
    try {
      frame.render(vsync, interval, shown);
    } finally {
      running = false;
      if (visible) followLine(vsync, deadline, interval);
      if (visible && delay == 0 && onMoved != null) onMoved.run();
      arm();
    }
  }

  // android shows each picture for a refresh, in their order. one begun before a late one is shown waits behind it,
  // and each after that waits as long, until the app rests. the waiting ones fill the refreshes the loop passes over
  private void followLine(double vsync, double deadline, double interval) {
    boolean late = late(vsync, interval);
    behind |= late;
    steady = late || vsync - lastVsync > 1.5 * interval ? 0 : steady + 1;
    lastVsync = vsync;
    if (steady == 0) measure++;
    // two in a row, as an app slower than the display has no line to shorten
    if (behind && steady == 2) measureLine(Double.isNaN(deadline) ? vsync + 2 * interval : deadline, interval);
  }

  // the display takes no picture later than two refreshes past the vsync its frame was due at, but for a late one
  private boolean late(double vsync, double interval) {
    double first = vsync - Math.floor(Math.max(0, vsync - due) / interval) * interval;
    return SystemClock.uptimeMillis() - first > 2 * interval;
  }

  // before the frame's own draw. the display takes a picture at its deadline or whole refreshes past it
  private void measureLine(double deadline, double interval) {
    View view = window.get();
    // SurfaceControl.Transaction.addTransactionCommittedListener was added in API 33 (Android 13)
    AttachedSurfaceControl surface = Build.VERSION.SDK_INT < 33 ? null : view.getRootSurfaceControl();
    if (surface == null) return;
    int asked = measure;
    surface.applyTransactionOnDraw(new SurfaceControl.Transaction().addTransactionCommittedListener(Runnable::run, () -> {
      double refreshes = (SystemClock.uptimeMillis() - deadline) / interval;
      main.post(() -> shortenLine(asked, refreshes));
    }));
    ViewTreeObserver draws = view.getViewTreeObserver();
    Runnable drawn = () -> {};
    draws.registerFrameCommitCallback(drawn);
    main.post(() -> {
      // a frame that drew nothing left the display a refresh to catch up in
      if (asked == measure && (!draws.isAlive() || draws.unregisterFrameCommitCallback(drawn))) forgetLine();
    });
  }

  private void shortenLine(int asked, double refreshes) {
    if (asked != measure) return;
    forgetLine();
    // a quarter of a refresh, as whole ms round down
    if (delay == 0) surplus = (int) Math.max(0, Math.min(LONGEST_LINE, Math.floor(refreshes + 0.25)));
  }

  private void forgetLine() {
    behind = false;
    steady = 0;
    surplus = 0;
    measure++;
  }
}
