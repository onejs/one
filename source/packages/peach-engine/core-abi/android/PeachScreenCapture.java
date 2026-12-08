package dev.peach.core;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.Rect;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.view.PixelCopy;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.BiConsumer;
import java.util.function.LongFunction;
import org.json.JSONObject;

final class PeachScreenCapture {
  private final PeachActivity activity;
  private final LongFunction<View> view;
  private final BiConsumer<String, String> emit;
  private final Handler main = new Handler(Looper.getMainLooper());
  private final ExecutorService images = Executors.newSingleThreadExecutor();
  private RecordingObserver recording;
  private ScreenshotObserver screenshots;
  private boolean watchScreenshots;
  private boolean started;
  private boolean closed;

  PeachScreenCapture(PeachActivity activity, LongFunction<View> view,
      BiConsumer<String, String> emit) {
    this.activity = activity;
    this.view = view;
    this.emit = emit;
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) throws Exception {
    Window window = activity.getWindow();
    int secure = WindowManager.LayoutParams.FLAG_SECURE;
    switch (method) {
      case "prevent":
        window.addFlags(secure);
        break;
      case "allow":
        window.clearFlags(secure);
        break;
      case "isPrevented":
        reply.accept(Boolean.toString((window.getAttributes().flags & secure) != 0), null);
        return;
      case "getState":
        if (recording != null) {
          reply.accept(JSONObject.quote(recording.state), null);
        } else if (Build.VERSION.SDK_INT >= 35) {
          RecordingObserver snapshot = new RecordingObserver();
          reply.accept(JSONObject.quote(snapshot.state), null);
          snapshot.close();
        } else {
          reply.accept(JSONObject.quote("unspecified"), null);
        }
        return;
      case "listen":
      case "unlisten": {
        boolean enabled = "listen".equals(method);
        switch (options.getString("channel")) {
          case "screenshot":
            watchScreenshots = enabled;
            updateScreenshotObserver();
            break;
          case "state":
            if (enabled && recording == null && Build.VERSION.SDK_INT >= 35) {
              recording = new RecordingObserver();
            } else if (!enabled && recording != null) {
              recording.close();
              recording = null;
            }
            break;
        }
        break;
      }
      case "captureWindow":
        capture(window, window.getDecorView(), method, reply);
        return;
      case "captureView":
        capture(window, view.apply(options.getLong("node")), method, reply);
        return;
      default:
        reply.accept(null, "E_NATIVE_SOURCE: Unknown ScreenCapture method");
        return;
    }
    reply.accept("null", null);
  }

  private void capture(Window window, View target, String method, BiConsumer<String, String> reply) {
    String error = "E_SCREEN_CAPTURE_RENDER: ScreenCapture." + method + ": ";
    if ((window.getAttributes().flags & WindowManager.LayoutParams.FLAG_SECURE) != 0) {
      reply.accept(null, error + "screen capture is prevented");
      return;
    }
    if (Build.VERSION.SDK_INT < 26) {
      reply.accept(null, error + "capture requires Android 8.0 or newer");
      return;
    }
    if (target == null || !target.isAttachedToWindow() || target.getRootView() != window.getDecorView()) {
      reply.accept(null, "E_SCREEN_CAPTURE_VIEW: ScreenCapture." + method + ": view is not in the active app window");
      return;
    }
    int[] location = new int[2];
    target.getLocationInWindow(location);
    Rect bounds = new Rect(location[0], location[1], location[0] + target.getWidth(),
        location[1] + target.getHeight());
    if (!bounds.intersect(0, 0, window.getDecorView().getWidth(), window.getDecorView().getHeight())) {
      reply.accept(null, error + "view has no drawable area");
      return;
    }
    Bitmap bitmap = Bitmap.createBitmap(bounds.width(), bounds.height(), Bitmap.Config.ARGB_8888);
    try {
      PixelCopy.request(window, bounds, bitmap, result -> {
        if (closed || result != PixelCopy.SUCCESS) {
          bitmap.recycle();
          if (!closed) reply.accept(null, error + "PixelCopy failed (" + result + ")");
          return;
        }
        images.execute(() -> write(bitmap, method, reply));
      }, main);
    } catch (RuntimeException failure) {
      bitmap.recycle();
      reply.accept(null, error + failure.getMessage());
    }
  }

  private void write(Bitmap bitmap, String method, BiConsumer<String, String> reply) {
    File file = null;
    try {
      File directory = new File(activity.getCacheDir(), "one-screen-capture");
      if (!directory.isDirectory() && !directory.mkdirs()) throw new IOException("cannot create capture directory");
      file = File.createTempFile("capture-", ".png", directory);
      try (FileOutputStream output = new FileOutputStream(file)) {
        if (!bitmap.compress(Bitmap.CompressFormat.PNG, 100, output)) throw new IOException("cannot encode PNG");
      }
      reply.accept(new JSONObject()
          .put("uri", Uri.fromFile(file).toString())
          .put("width", bitmap.getWidth())
          .put("height", bitmap.getHeight())
          .put("size", file.length()).toString(), null);
    } catch (Exception failure) {
      if (file != null) file.delete();
      reply.accept(null, "E_SCREEN_CAPTURE_WRITE: ScreenCapture." + method + ": " + failure.getMessage());
    } finally {
      bitmap.recycle();
    }
  }

  void setStarted(boolean started) {
    this.started = started;
    updateScreenshotObserver();
  }

  private void updateScreenshotObserver() {
    if (started && watchScreenshots && screenshots == null && Build.VERSION.SDK_INT >= 34) {
      screenshots = new ScreenshotObserver();
    } else if ((!started || !watchScreenshots) && screenshots != null) {
      screenshots.close();
      screenshots = null;
    }
  }

  private final class ScreenshotObserver {
    private final Activity.ScreenCaptureCallback callback =
        () -> emit.accept("@one/ScreenCapture/screenshot", Long.toString(System.currentTimeMillis()));

    ScreenshotObserver() {
      activity.registerScreenCaptureCallback(activity::runOnUiThread, callback);
    }

    void close() { activity.unregisterScreenCaptureCallback(callback); }
  }

  private final class RecordingObserver {
    private final WindowManager manager = activity.getWindowManager();
    private String state;
    private final java.util.function.Consumer<Integer> callback = value -> {
      String next = recordingState(value);
      if (next.equals(state)) return;
      state = next;
      emit.accept("@one/ScreenCapture/state", JSONObject.quote(next));
    };

    RecordingObserver() {
      state = recordingState(manager.addScreenRecordingCallback(activity::runOnUiThread, callback));
    }

    void close() { manager.removeScreenRecordingCallback(callback); }

    private String recordingState(int value) {
      return value == WindowManager.SCREEN_RECORDING_STATE_VISIBLE ? "active" : "inactive";
    }
  }

  void close() {
    closed = true;
    setStarted(false);
    if (recording != null) recording.close();
    images.shutdown();
  }
}
