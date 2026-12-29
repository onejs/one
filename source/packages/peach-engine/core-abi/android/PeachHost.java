package dev.peach.core;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.os.Handler;
import android.os.Looper;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

// the app process's One runtime. an activity attaches its window to it, and with no
// activity a background job starts it headless: the program runs its native setup
// file, and the root waits for the first activity. services that need no window
// answer here while none is attached.
final class PeachHost {
  static {
    System.loadLibrary("bun");
    System.loadLibrary("peach");
  }

  private static PeachHost instance;
  private final Context context;
  private final Handler main = new Handler(Looper.getMainLooper());
  private final Runnable runtimeTimer = PeachHost::runRuntimeTasks;
  private PeachActivity activity;
  private PeachFileSystem fileSystem;
  private final PeachFonts.Registry fonts = new PeachFonts.Registry();
  final PeachScreenOrientation screenOrientation = new PeachScreenOrientation(this::emit);
  private boolean started;

  private PeachHost(Context context) {
    this.context = context;
    bind();
  }

  static synchronized PeachHost get(Context context) {
    if (instance == null) instance = new PeachHost(context.getApplicationContext());
    return instance;
  }

  void attach(PeachActivity activity) {
    this.activity = activity;
    started = true;
  }

  void detach(PeachActivity activity) {
    if (this.activity != activity) return;
    this.activity = null;
    PeachBackgroundTasks.attach(this::emit);
  }

  // starts the app's program for a background job when no activity has
  void startHeadless() {
    if (started) return;
    started = true;
    PeachBackgroundTasks.attach(this::emit);
    int night = context.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK;
    if (!startHeadless(night == Configuration.UI_MODE_NIGHT_YES))
      throw new IllegalStateException("One runtime startup failed");
  }

  synchronized PeachFileSystem fileSystem() {
    if (fileSystem == null) fileSystem = new PeachFileSystem(context);
    return fileSystem;
  }

  PeachFonts.Registry fonts() {
    return fonts;
  }

  private void emit(String channel, String payload) {
    main.post(() -> deliverNativeSourceEvent(channel, payload));
  }

  @SuppressWarnings("unused") // called by the native runtime
  private void scheduleRuntimeTimer(double delay) {
    main.removeCallbacks(runtimeTimer);
    if (Double.isFinite(delay)) main.postDelayed(runtimeTimer, (long) Math.ceil(delay));
  }

  @SuppressWarnings("unused") // called by the native runtime
  private boolean callNativeSource(int request, String payload) {
    if (activity != null) return activity.callNativeSource(request, payload);
    if (!payload.startsWith("[\"@one/")) return false;
    BiConsumer<String, String> reply =
        (result, error) -> main.post(() -> deliverNativeSourceReply(request, result, error));
    main.post(() -> {
      try {
        JSONArray call = new JSONArray(payload);
        String service = call.getString(0);
        String method = call.getString(1);
        JSONObject options = new JSONObject(call.getString(2));
        switch (service) {
          case "@one/BackgroundTasks": PeachBackgroundTasks.call(context, method, options, reply); break;
          case "@one/FileSystem": fileSystem().call(method, options, reply); break;
          case "@one/ScreenOrientation": screenOrientation.call(method, options, reply); break;
          case "@one/ProtectedStore":
            reply.accept(null, "E_PROTECTED_STORE_AUTH: ProtectedStore requires an active window");
            break;
          default:
            reply.accept(null, "E_NATIVE_SOURCE: " + service.substring(5)
                + " needs the app's window, which a background run does not open");
        }
      } catch (Exception failure) {
        reply.accept(null, "E_NATIVE_SOURCE: " + failure.getMessage());
      }
    });
    return true;
  }

  // synchronous One service calls from the JS thread; each returns a {value} or {error} reply
  @SuppressWarnings("unused") // called by the native runtime
  private String serviceSync(String service, String method, String options) {
    if (activity != null) return activity.serviceSync(service, method, options);
    switch (service) {
      case "BackgroundTasks": return PeachBackgroundTasks.sync(context, method, options);
      case "FileSystem": return fileSystem().sync(method, options);
      default:
        return "{\"error\":\"E_NATIVE_SOURCE: " + service
            + " needs the app's window, which a background run does not open\"}";
    }
  }

  @SuppressWarnings("unused") // called by the native runtime
  private String platformConstants() throws JSONException {
    Context owner = activity != null ? activity : context;
    return PeachDevice.platformConstants(owner.getResources().getConfiguration());
  }

  @SuppressWarnings("unused") // called by the native runtime
  private String[] appInfo() {
    String id = context.getPackageName();
    try {
      PackageInfo info = context.getPackageManager().getPackageInfo(id, 0);
      return new String[] {info.versionName, Long.toString(info.getLongVersionCode()), id};
    } catch (PackageManager.NameNotFoundException unavailable) {
      return new String[] {null, null, id};
    }
  }

  @SuppressWarnings("unused") // called by the native runtime
  private String androidStorage(String method, String key, String value) {
    SharedPreferences storage = context.getSharedPreferences("one.storage", Context.MODE_PRIVATE);
    switch (method) {
      case "get":
        return new JSONArray().put(storage.getString(key, null)).toString();
      case "set":
        return storage.edit().putString(key, value).commit() ? "[]" : null;
      case "remove":
        return storage.edit().remove(key).commit() ? "[]" : null;
      case "keys":
        return new JSONArray(storage.getAll().keySet()).toString();
      default:
        return null;
    }
  }

  @SuppressWarnings("unused") // called by the native runtime
  private String[] sqlitePaths() {
    java.io.File external = context.getExternalFilesDir(null);
    return new String[] {
      context.getDatabasePath("one.db").getParent() + java.io.File.separator,
      context.getFilesDir().getPath(),
      external == null ? null : external.getPath(),
    };
  }

  private native void bind();
  private native boolean startHeadless(boolean dark);
  private static native void runRuntimeTasks();
  static native void prefault();
  static native void deliverNativeSourceReply(int request, String result, String error);
  static native void deliverNativeSourceEvent(String channel, String payload);
}
