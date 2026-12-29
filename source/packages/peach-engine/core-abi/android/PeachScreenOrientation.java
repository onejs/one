package dev.peach.core;

import android.app.Activity;
import android.content.pm.ActivityInfo;
import android.content.res.Configuration;
import android.hardware.display.DisplayManager;
import android.view.Display;
import android.view.Surface;
import android.view.View;
import androidx.core.view.OneShotPreDrawListener;
import java.util.function.BiConsumer;
import org.json.JSONObject;

final class PeachScreenOrientation implements DisplayManager.DisplayListener {
  private static final String SCENE = "E_SCREEN_ORIENTATION_SCENE: ScreenOrientation requires an active window";
  private static final String UNSUPPORTED = "E_SCREEN_ORIENTATION_UNSUPPORTED: ScreenOrientation: ";
  private Activity activity;
  private View root;
  private final BiConsumer<String, String> emit;
  private boolean listening;
  private boolean watching;
  private String previous;
  private String target;
  private int restore;
  private BiConsumer<String, String> pending;
  private final Runnable timeout = () -> cancel(
      "E_SCREEN_ORIENTATION_TIMEOUT: ScreenOrientation: window did not reach the requested orientation");

  PeachScreenOrientation(BiConsumer<String, String> emit) {
    this.emit = emit;
  }

  private String current() {
    Display display = root.getDisplay();
    if (display == null) return "unknown";
    int rotation = display.getRotation();
    // the window determines the axis in split screen, rotation distinguishes its two sides
    switch (activity.getResources().getConfiguration().orientation) {
      case Configuration.ORIENTATION_PORTRAIT:
        return rotation == Surface.ROTATION_180 || rotation == Surface.ROTATION_90
            ? "portraitUpsideDown" : "portrait";
      case Configuration.ORIENTATION_LANDSCAPE:
        return rotation == Surface.ROTATION_180 || rotation == Surface.ROTATION_270
            ? "landscapeRight" : "landscapeLeft";
      default: return "unknown";
    }
  }

  private static int request(String lock) {
    switch (lock) {
      case "portrait": return ActivityInfo.SCREEN_ORIENTATION_PORTRAIT;
      case "portraitUpsideDown": return ActivityInfo.SCREEN_ORIENTATION_REVERSE_PORTRAIT;
      case "landscapeLeft": return ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE;
      case "landscapeRight": return ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE;
      case "landscape": return ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE;
      default: return ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED;
    }
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply)
      throws android.content.pm.PackageManager.NameNotFoundException {
    if (method.equals("listen") || method.equals("unlisten")) {
      listening = method.equals("listen");
      previous = root == null ? null : current();
      watch();
      reply.accept("null", null);
      return;
    }
    if (root == null || root.getDisplay() == null) {
      reply.accept(null, SCENE);
      return;
    }
    if (method.equals("getOrientation")) {
      reply.accept(JSONObject.quote(current()), null);
      return;
    }
    boolean unlock = method.equals("unlock");
    int manifest = activity.getPackageManager().getActivityInfo(activity.getComponentName(), 0).screenOrientation;
    String lock = options.optString("orientation");
    int next = unlock ? manifest : request(lock);
    if (!unlock && (next == ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
        || (manifest == ActivityInfo.SCREEN_ORIENTATION_PORTRAIT && lock.startsWith("landscape"))
        || (manifest == ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE && lock.startsWith("portrait")))) {
      reply.accept(null, UNSUPPORTED + "orientation is outside the app's manifest");
      return;
    }
    if (pending != null && lock.equals(target)) {
      pending = pending.andThen(reply);
      return;
    }
    if (pending == null) restore = activity.getRequestedOrientation();
    try {
      activity.setRequestedOrientation(next);
    } catch (IllegalStateException | SecurityException e) {
      reply.accept(null, UNSUPPORTED + e.getMessage());
      return;
    }
    if (pending != null) finish(null, UNSUPPORTED + "lock was superseded");
    if (unlock) {
      reply.accept(JSONObject.quote(current()), null);
      return;
    }
    pending = reply;
    target = lock;
    root.postDelayed(timeout, 10000);
    watch();
    deliver();
  }

  private void finish(String value, String error) {
    root.removeCallbacks(timeout);
    pending.accept(value, error);
    pending = null;
    watch();
  }

  private void cancel(String error) {
    if (pending == null) return;
    activity.setRequestedOrientation(restore);
    finish(null, error);
  }

  private void deliver() {
    if (!watching) return;
    String value = current();
    if (listening && previous != null && !value.equals(previous))
      emit.accept("@one/ScreenOrientation", JSONObject.quote(value));
    previous = value;
    if (pending != null && (value.equals(target) ||
        (target.equals("landscape") && value.startsWith("landscape")))) {
      finish(JSONObject.quote(value), null);
    }
  }

  void resume(Activity owner, View view) {
    activity = owner;
    root = view;
    watch();
    changed();
  }

  void pause(Activity owner) {
    if (owner != activity) return;
    cancel(SCENE);
    root = null;
    watch();
    activity = null;
  }

  private void watch() {
    boolean needed = root != null && (listening || pending != null);
    if (needed == watching) return;
    watching = needed;
    DisplayManager displays = activity.getSystemService(DisplayManager.class);
    if (needed) displays.registerDisplayListener(this, null);
    else displays.unregisterDisplayListener(this);
  }

  void changed() {
    if (!watching) return;
    OneShotPreDrawListener.add(root, this::deliver);
    root.invalidate();
  }

  // a half turn can change the display rotation without resizing the window
  @Override public void onDisplayChanged(int id) {
    if (!watching) return;
    Display display = root.getDisplay();
    if (display != null && display.getDisplayId() == id) changed();
  }
  @Override public void onDisplayAdded(int id) {}
  @Override public void onDisplayRemoved(int id) {}
}
