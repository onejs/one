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
  private double wanted = Double.NaN;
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
  // the window moves by itself, as it does for its keyboard
  private boolean moving;
  // its steps come once the display's callbacks have run
  private boolean stepsAfter;
  // ms of the vsync that had a step last, and of the display's last callback
  private long stepped, called;
  // the display's frame, while it waits for the window's step
  private Runnable waiting;
  private final Runnable unstepped = this::goOnWithoutStep;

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
    stopWaiting();
    run(time / 1_000_000.0, Double.NaN, Double.NaN);
  }

  // android takes a step of the window's own once the display's callbacks have run, and draws it at once. so while
  // the window moves the display is asked at each refresh, and its frame waits for the step
  void startSteps() {
    moving = true;
    stepsAfter = true;
    ask();
  }

  // a finger's comes ahead of the display's callbacks, which have none to wait for then
  void step() {
    moving = true;
    stepped = AnimationUtils.currentAnimationTimeMillis();
    // one that comes while the display is not asked tells nothing of the next
    if (called == stepped) stepsAfter = true;
    else if (!Double.isNaN(due)) stepsAfter = false;
    if (waiting != null) begin();
  }

  void endSteps() {
    moving = false;
    ask();
  }

  void close() {
    visible = false;
    delay = Double.NaN;
    waiting = null;
    display.cancel();
    main.removeCallbacksAndMessages(null);
  }

  private void arm() {
    wanted = SystemClock.uptimeMillis() + delay;
    ask();
  }

  private void ask() {
    if (running || waiting != null) return;
    display.cancel();
    due = Double.NaN;
    // the display's line drains while the app rests
    if (delay != 0) surplus = 0;
    double next = moving ? 0 : Math.max(0, wanted - SystemClock.uptimeMillis());
    if (!visible || held || Double.isNaN(next)) return;
    due = SystemClock.uptimeMillis() + next;
    display.schedule(next);
  }

  private void onVsync(double vsync, double deadline, double shown) {
    called = AnimationUtils.currentAnimationTimeMillis();
    if (!moving || stepped == called) {
      run(vsync, deadline, shown);
      return;
    }
    // until the step comes, or another movement starts
    moving = false;
    waiting = () -> run(vsync, deadline, shown);
    // ahead of what a pending draw holds back
    if (stepsAfter) main.postAtFrontOfQueue(unstepped);
    else goOnWithoutStep();
  }

  // as when a finger holds the keyboard still
  private void goOnWithoutStep() {
    if (delay == 0 || wanted <= called) {
      begin();
      return;
    }
    stopWaiting();
    ask();
  }

  private void stopWaiting() {
    waiting = null;
    main.removeCallbacks(unstepped);
  }

  private void begin() {
    Runnable frame = waiting;
    stopWaiting();
    if (visible && !held) frame.run();
    else ask();
  }

  private void run(double vsync, double deadline, double shown) {
    // a window that takes a step draws in this refresh, whether a frame begins or not
    if (surplus > 0 && stepped != called) {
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
