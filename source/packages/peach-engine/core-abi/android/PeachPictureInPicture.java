package dev.peach.core;

import android.app.Activity;
import android.app.PictureInPictureParams;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.util.Rational;
import java.util.function.BiConsumer;
import org.json.JSONException;
import org.json.JSONObject;

// UI.PictureInPicture on Android: the activity itself enters picture in
// picture, sized to the component's aspect ratio, and the JS side shows only
// the component's children while it is there.
final class PeachPictureInPicture {
  private final Activity activity;
  private final BiConsumer<String, String> emit;
  private boolean autoEnter;
  private Rational aspect = new Rational(16, 9);

  PeachPictureInPicture(Activity activity, BiConsumer<String, String> emit) {
    this.activity = activity;
    this.emit = emit;
  }

  private PictureInPictureParams params() {
    return new PictureInPictureParams.Builder().setAspectRatio(aspect).setAutoEnterEnabled(autoEnter).build();
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) throws JSONException {
    if (!activity.getPackageManager().hasSystemFeature(PackageManager.FEATURE_PICTURE_IN_PICTURE)) {
      reply.accept(null, "E_PICTURE_IN_PICTURE_UNAVAILABLE: PictureInPicture: this device has no picture in picture");
      return;
    }
    try {
      run(method, options, reply);
    } catch (IllegalStateException unsupported) {
      // the activity was built without supportsPictureInPicture
      reply.accept(null, "E_PICTURE_IN_PICTURE_UNAVAILABLE: PictureInPicture: set native.app.pictureInPicture");
    }
  }

  private void run(String method, JSONObject options, BiConsumer<String, String> reply) throws JSONException {
    switch (method) {
      case "configure": {
        autoEnter = options.getBoolean("autoEnter");
        double width = options.getDouble("width"), height = options.getDouble("height");
        // android accepts aspect ratios between 1:2.39 and 2.39:1
        if (width > 0 && height > 0) {
          double ratio = Math.max(1 / 2.39, Math.min(2.39, width / height));
          aspect = new Rational((int) Math.round(ratio * 10000), 10000);
        }
        activity.setPictureInPictureParams(params());
        reply.accept("null", null);
        return;
      }
      case "setActive": {
        boolean active = options.getBoolean("active");
        if (active && !activity.isInPictureInPictureMode()) {
          if (!activity.enterPictureInPictureMode(params())) {
            reply.accept(null, "E_PICTURE_IN_PICTURE_FAILED: PictureInPicture: the system refused picture in picture");
            return;
          }
        } else if (!active && activity.isInPictureInPictureMode()) {
          // bringing the task to the front expands the activity out of picture in picture
          activity.startActivity(new Intent(activity, activity.getClass())
              .addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT));
        }
        reply.accept("null", null);
        return;
      }
      default:
        reply.accept(null, "E_NATIVE_SOURCE: Unknown PictureInPicture method " + method);
    }
  }

  void onModeChanged(boolean active) {
    emit.accept("@one/PictureInPicture", active ? "true" : "false");
  }
}
