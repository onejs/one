package dev.peach.core;

import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.Display;
import android.view.Window;
import android.view.WindowManager;

// asks for a high rate while the app moves, as the ios host asks its display link. a display that rests runs slower,
// and may stay slow for what then begins to move. each ask lays the window out, so one lasts until nothing has moved
// for a second
final class PeachWindowRate {
  private static final long REST_MS = 1000;
  // the ios host's 80 to 120 hz. 119.88 is some displays' 120
  private static final float SLOWEST = 80, BEST = 119.5f;

  private final Window window;
  private final Handler handler = new Handler(Looper.getMainLooper());
  private final Runnable rest = this::rest;
  private boolean moving;
  private long movedAt;
  private float asked;

  PeachWindowRate(Window window) { this.window = window; }

  // the app drew a frame and wants the next at the next vsync
  void moved() {
    movedAt = SystemClock.uptimeMillis();
    if (moving) return;
    moving = true;
    ask(highRate());
    handler.postDelayed(rest, REST_MS);
  }

  void close() { handler.removeCallbacks(rest); }

  private void rest() {
    long left = movedAt + REST_MS - SystemClock.uptimeMillis();
    if (left > 0) {
      handler.postDelayed(rest, left);
      return;
    }
    moving = false;
    ask(0);
  }

  private void ask(float rate) {
    WindowManager.LayoutParams attributes = window.getAttributes();
    // a rate the app's own native code asked for stands
    boolean ours = attributes.preferredRefreshRate == asked;
    asked = ours ? rate : 0;
    if (!ours || attributes.preferredRefreshRate == rate) return;
    attributes.preferredRefreshRate = rate;
    window.setAttributes(attributes);
  }

  @SuppressWarnings("deprecation")
  private Display windowDisplay() {
    return Build.VERSION.SDK_INT >= Build.VERSION_CODES.R
        ? window.getContext().getDisplay()
        : window.getWindowManager().getDefaultDisplay();
  }

  // the display's rate nearest above 120 hz, or else its highest. 0 for a display without a high one
  private float highRate() {
    Display display = windowDisplay();
    if (display == null) return 0;
    Display.Mode mode = display.getMode();
    float rate = 0;
    for (Display.Mode each : display.getSupportedModes()) {
      if (each.getPhysicalWidth() != mode.getPhysicalWidth() || each.getPhysicalHeight() != mode.getPhysicalHeight()) continue;
      float other = each.getRefreshRate();
      if (rate < BEST ? other > rate : other >= BEST && other < rate) rate = other;
    }
    return rate < SLOWEST ? 0 : rate;
  }
}
