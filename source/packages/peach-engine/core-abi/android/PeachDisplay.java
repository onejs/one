package dev.peach.core;

import android.app.Activity;
import android.content.Intent;
import android.database.ContentObserver;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.WindowManager.LayoutParams;
import java.util.HashSet;
import java.util.function.BiConsumer;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachDisplay extends ContentObserver {
  private final Activity activity;
  private final BiConsumer<String, String> emit;
  private final HashSet<String> awake = new HashSet<>();
  private BiConsumer<String, String> permission;
  private float previous;
  private boolean listening;

  PeachDisplay(Activity activity, BiConsumer<String, String> emit) {
    super(new Handler(Looper.getMainLooper()));
    this.activity = activity;
    this.emit = emit;
  }

  void keepAwake(String method, JSONObject options, BiConsumer<String, String> reply) throws JSONException {
    if (method.equals("isEnabled")) {
      reply.accept(Boolean.toString(!awake.isEmpty()), null);
      return;
    }
    String tag = options.getString("tag");
    if (options.getBoolean("enabled")) awake.add(tag);
    else awake.remove(tag);
    if (awake.isEmpty()) activity.getWindow().clearFlags(LayoutParams.FLAG_KEEP_SCREEN_ON);
    else activity.getWindow().addFlags(LayoutParams.FLAG_KEEP_SCREEN_ON);
    reply.accept("null", null);
  }

  private float system() {
    return Settings.System.getInt(activity.getContentResolver(), Settings.System.SCREEN_BRIGHTNESS, 255) / 255f;
  }

  private float current() {
    float value = activity.getWindow().getAttributes().screenBrightness;
    return value < 0 ? system() : value;
  }

  private String permissions() {
    boolean granted = Settings.System.canWrite(activity);
    return "{\"status\":\"" + (granted ? "granted" : "denied") + "\",\"granted\":" + granted
        + ",\"canAskAgain\":" + !granted + "}";
  }

  void resume() {
    if (permission != null) permission.accept(permissions(), null);
    permission = null;
  }

  @Override public void onChange(boolean selfChange) {
    if (!listening) return;
    float value = current();
    if (value != previous) emit.accept("@one/Brightness", "{\"brightness\":" + value + "}");
    previous = value;
  }

  void brightness(String method, JSONObject options, BiConsumer<String, String> reply) throws JSONException {
    LayoutParams attributes = activity.getWindow().getAttributes();
    String result = "null";
    switch (method) {
      case "get": result = Float.toString(current()); break;
      case "getSystem": result = Float.toString(system()); break;
      case "isUsingSystem": result = Boolean.toString(attributes.screenBrightness < 0); break;
      case "getSystemMode":
        int mode = Settings.System.getInt(activity.getContentResolver(), Settings.System.SCREEN_BRIGHTNESS_MODE, -1);
        result = JSONObject.quote(mode == Settings.System.SCREEN_BRIGHTNESS_MODE_AUTOMATIC ? "automatic"
            : mode == Settings.System.SCREEN_BRIGHTNESS_MODE_MANUAL ? "manual" : "unknown");
        break;
      case "restoreSystem":
      case "set":
        attributes.screenBrightness = method.equals("set") ? (float) options.getDouble("value") : -1;
        activity.getWindow().setAttributes(attributes);
        onChange(false);
        break;
      case "setSystem":
      case "setSystemMode":
        boolean settingMode = method.equals("setSystemMode");
        int value = settingMode ? (options.getString("mode").equals("automatic")
            ? Settings.System.SCREEN_BRIGHTNESS_MODE_AUTOMATIC : Settings.System.SCREEN_BRIGHTNESS_MODE_MANUAL)
            : (int) Math.round(options.getDouble("value") * 255);
        if (!Settings.System.canWrite(activity) || !Settings.System.putInt(activity.getContentResolver(),
            settingMode ? Settings.System.SCREEN_BRIGHTNESS_MODE : Settings.System.SCREEN_BRIGHTNESS, value)) {
          reply.accept(null, "E_BRIGHTNESS_PERMISSION: Brightness." + method + ": write settings permission required");
          return;
        }
        break;
      case "requestPermissions":
        if (!Settings.System.canWrite(activity)) {
          if (permission != null) {
            reply.accept(null, "E_BRIGHTNESS_BUSY: Brightness.requestPermissions: already in progress");
            return;
          }
          activity.startActivity(new Intent(Settings.ACTION_MANAGE_WRITE_SETTINGS,
              Uri.fromParts("package", activity.getPackageName(), null)));
          permission = reply;
          return;
        }
        result = permissions();
        break;
      case "getPermissions": result = permissions(); break;
      case "listen":
        if (!listening) {
          previous = current();
          activity.getContentResolver().registerContentObserver(
              Settings.System.getUriFor(Settings.System.SCREEN_BRIGHTNESS), false, this);
          listening = true;
        }
        break;
      case "unlisten": close(); break;
      default: throw new IllegalArgumentException(method);
    }
    reply.accept(result, null);
  }

  void close() {
    if (listening) activity.getContentResolver().unregisterContentObserver(this);
    listening = false;
  }
}
