package dev.peach.core;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.net.Uri;
import android.text.TextUtils;
import androidx.core.content.ContextCompat;
import androidx.core.content.FileProvider;
import java.io.File;
import java.util.ArrayList;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachShare extends BroadcastReceiver {
  private static final int REQUEST = 0x6201;
  private final Activity activity;
  private final String action;
  private BiConsumer<String, String> reply;
  private String chosen;

  PeachShare(Activity activity) {
    this.activity = activity;
    action = activity.getPackageName() + ".ONE_SHARE_CHOSEN";
  }

  static Intent send(String title, String message) {
    Intent send = new Intent(Intent.ACTION_SEND).setType("text/plain");
    if (title != null) send.putExtra(Intent.EXTRA_SUBJECT, title);
    if (message != null) send.putExtra(Intent.EXTRA_TEXT, message);
    return send;
  }

  void share(JSONArray items, boolean active, BiConsumer<String, String> callback) throws JSONException {
    if (!active) {
      callback.accept(null, "E_SHARE_PRESENTATION: Share.share: no foreground activity");
      return;
    }
    if (reply != null) {
      callback.accept(null, "E_SHARE_BUSY: Share.share: a share sheet is already open");
      return;
    }
    if (items.length() == 0) {
      callback.accept(null, "E_SHARE_ITEMS: Share.share: at least one item is required");
      return;
    }
    ArrayList<Uri> files = new ArrayList<>();
    ArrayList<String> texts = new ArrayList<>();
    for (int i = 0; i < items.length(); i++) {
      JSONObject item = items.getJSONObject(i);
      String type = item.getString("type");
      String value = item.getString("value");
      if ("text".equals(type) && !value.isEmpty()) {
        texts.add(value);
      } else if ("url".equals(type) || "file".equals(type)) {
        Uri uri = Uri.parse(value);
        boolean file = "file".equals(type);
        if (!uri.isAbsolute() || file != "file".equalsIgnoreCase(uri.getScheme()) ||
            (file && (!uri.isHierarchical() || TextUtils.isEmpty(uri.getPath()) ||
                (!TextUtils.isEmpty(uri.getAuthority()) && !"localhost".equals(uri.getAuthority())) ||
                uri.getQuery() != null || uri.getFragment() != null))) {
          callback.accept(null, "E_SHARE_URL: Share.share: expected an absolute URL of the declared type");
          return;
        }
        if (!file) texts.add(value);
        else {
          File path = new File(uri.getPath());
          if (!path.isFile()) {
            callback.accept(null, "E_SHARE_FILE: Share.share: expected an existing file");
            return;
          }
          try {
            files.add(FileProvider.getUriForFile(activity, activity.getPackageName() + ".one.capture", path));
          } catch (IllegalArgumentException outsideCache) {
            callback.accept(null, "E_SHARE_FILE: Share.share: file must be in the app cache");
            return;
          }
        }
      } else {
        callback.accept(null, "E_SHARE_ITEMS: Share.share: expected nonempty text, URL or file");
        return;
      }
    }
    Intent intent = send(null, texts.isEmpty() ? null : TextUtils.join("\n", texts));
    if (!files.isEmpty()) {
      ClipData clip = ClipData.newRawUri(null, files.get(0));
      for (int i = 1; i < files.size(); i++) clip.addItem(new ClipData.Item(files.get(i)));
      intent.setClipData(clip);
      intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
      String mime = activity.getContentResolver().getType(files.get(0));
      intent.setType(files.size() == 1 && mime != null ? mime : "*/*");
      if (files.size() == 1) intent.putExtra(Intent.EXTRA_STREAM, files.get(0));
      else intent.setAction(Intent.ACTION_SEND_MULTIPLE).putParcelableArrayListExtra(Intent.EXTRA_STREAM, files);
    }
    ContextCompat.registerReceiver(activity, this, new IntentFilter(action), ContextCompat.RECEIVER_NOT_EXPORTED);
    reply = callback;
    try {
      PendingIntent sender = PendingIntent.getBroadcast(activity, REQUEST, new Intent(action).setPackage(activity.getPackageName()),
          PendingIntent.FLAG_ONE_SHOT | PendingIntent.FLAG_MUTABLE);
      activity.startActivityForResult(Intent.createChooser(intent, null, sender.getIntentSender()), REQUEST);
    } catch (RuntimeException failure) {
      close();
      callback.accept(null, "E_SHARE_FAILED: Share.share: " + failure.getMessage());
    }
  }

  @Override public void onReceive(Context context, Intent intent) {
    ComponentName component = intent.getParcelableExtra(Intent.EXTRA_CHOSEN_COMPONENT);
    if (component != null) chosen = component.flattenToString();
  }

  boolean onResult(int code, int result, Intent data) {
    if (code != REQUEST || reply == null) return false;
    if (data != null) onReceive(activity, data);
    // the chooser's broadcast and activity result travel on separate queues.
    activity.getWindow().getDecorView().postDelayed(() -> {
      if (reply == null) return;
      String extra = chosen == null ? "" : ",\"activityType\":" + JSONObject.quote(chosen);
      reply.accept("{\"completed\":" + (result == Activity.RESULT_OK || chosen != null) + extra + "}", null);
      close();
    }, chosen == null ? 800 : 0);
    return true;
  }

  void close() {
    if (reply != null) activity.unregisterReceiver(this);
    chosen = null;
    reply = null;
  }
}
