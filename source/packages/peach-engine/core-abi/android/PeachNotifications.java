package dev.peach.core;

import android.Manifest;
import android.app.AlarmManager;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.Bundle;
import android.service.notification.StatusBarNotification;
import androidx.core.app.NotificationCompat;
import java.lang.ref.WeakReference;
import java.util.HashMap;
import java.util.Map;
import java.util.UUID;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

public final class PeachNotifications extends BroadcastReceiver {
  private static final String STORE = "one-notifications";
  private static final String ALARM = "dev.peach.core.NOTIFICATION_ALARM";
  private static final String TAP = "dev.peach.core.NOTIFICATION_TAP";
  private static final String PAYLOAD = "dev.peach.core.NOTIFICATION";
  private static final String DEFAULT_CHANNEL = "default";
  private static WeakReference<PeachActivity> foreground = new WeakReference<>(null);
  private static final Map<String, Delivery> deliveries = new HashMap<>();
  private static final Handler main = new Handler(Looper.getMainLooper());

  private static final class Delivery {
    final Context context;
    final JSONObject notification;
    final String channel;

    Delivery(Context context, JSONObject notification, String channel) {
      this.context = context;
      this.notification = notification;
      this.channel = channel;
    }
  }

  static void resume(PeachActivity activity) { foreground = new WeakReference<>(activity); }

  static void pause(PeachActivity activity) {
    if (foreground.get() == activity) foreground.clear();
  }

  static void emitPushEvent(PeachActivity activity, String event, String token, String error) {
    try {
      JSONObject value = token != null
          ? new JSONObject().put("type", "android").put("data", token)
          : new JSONObject().put("error", error == null ? "FCM did not return a registration token" : error);
      activity.emitNotification(event, value);
    } catch (JSONException failure) {
      android.util.Log.e("One", "Invalid push registration result", failure);
    }
  }

  static void pushToken(String token) {
    main.post(() -> {
      PeachActivity activity = foreground.get();
      if (activity != null) emitPushEvent(activity, "pushToken", token, null);
    });
  }

  static void push(Context context, String identifier, String title, String body,
      String channel, Map<String, String> data) {
    main.post(() -> {
      try {
        JSONObject request = new JSONObject()
            .put("identifier", identifier == null ? UUID.randomUUID().toString() : identifier)
            .put("trigger", new JSONObject().put("type", "push"))
            .put("content", new JSONObject().put("title", title == null ? JSONObject.NULL : title)
                .put("body", body == null ? JSONObject.NULL : body).put("subtitle", JSONObject.NULL)
                .put("data", new JSONObject(data)).put("sound", true).put("badge", JSONObject.NULL)
                .put("categoryIdentifier", JSONObject.NULL));
        deliver(context, request, channel == null ? DEFAULT_CHANNEL : channel);
      } catch (JSONException failure) {
        android.util.Log.e("One", "Invalid push notification", failure);
      }
    });
  }

  static JSONObject permission(PeachActivity activity) throws JSONException {
    boolean enabled = enabled(activity);
    NotificationManager notifications = activity.getSystemService(NotificationManager.class);
    boolean granted = enabled && notifications.areNotificationsEnabled();
    boolean requestable = enabled && Build.VERSION.SDK_INT >= 33 &&
        activity.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED;
    boolean asked = storage(activity).getBoolean("permission-requested", false);
    boolean canAsk = requestable && (!asked ||
        activity.shouldShowRequestPermissionRationale(Manifest.permission.POST_NOTIFICATIONS));
    return new JSONObject()
        .put("granted", granted)
        .put("canAskAgain", canAsk)
        .put("status", granted ? "granted" : canAsk && !asked ? "undetermined" : "denied");
  }

  private static boolean enabled(Context context) {
    try {
      return context.getPackageManager().getReceiverInfo(new ComponentName(context, PeachNotifications.class), 0).enabled;
    } catch (PackageManager.NameNotFoundException unavailable) {
      return false;
    }
  }

  static void markPermissionRequested(Context context) {
    storage(context).edit().putBoolean("permission-requested", true).apply();
  }

  static Object call(PeachActivity activity, String operation, Object value) throws JSONException {
    NotificationManager notifications = activity.getSystemService(NotificationManager.class);
    switch (operation) {
      case "getPermissions": return permission(activity);
      case "setChannel": {
        JSONObject input = (JSONObject) value;
        JSONObject options = input.getJSONObject("channel");
        NotificationChannel channel = new NotificationChannel(
            input.getString("channelId"), options.getString("name"), options.getInt("importance"));
        if (options.has("description")) channel.setDescription(options.getString("description"));
        channel.setShowBadge(options.optBoolean("showBadge", true));
        if (!options.optBoolean("sound", true)) channel.setSound(null, null);
        JSONArray vibration = options.optJSONArray("vibrationPattern");
        if (vibration != null) {
          long[] pattern = new long[vibration.length()];
          for (int index = 0; index < pattern.length; index++) pattern[index] = vibration.getLong(index);
          channel.setVibrationPattern(pattern);
        }
        notifications.createNotificationChannel(channel);
        return channelRecord(notifications.getNotificationChannel(channel.getId()));
      }
      case "getChannel": return channelRecord(notifications.getNotificationChannel((String) value));
      case "getChannels": {
        JSONArray list = new JSONArray();
        for (NotificationChannel channel : notifications.getNotificationChannels()) list.put(channelRecord(channel));
        return list;
      }
      case "deleteChannel": notifications.deleteNotificationChannel((String) value); return JSONObject.NULL;
      case "schedule":
        if (!enabled(activity)) throw new IllegalArgumentException("Set native.app.notifications before scheduling");
        if (!(value instanceof JSONObject)) throw new IllegalArgumentException("A notification request is required");
        return schedule(activity, (JSONObject) value);
      case "getAllScheduled": {
        JSONArray list = new JSONArray();
        for (String key : storage(activity).getAll().keySet()) {
          if (key.startsWith("pending:")) {
            JSONObject stored = read(activity, key);
            if (stored != null) list.put(stored.getJSONObject("request"));
          }
        }
        return list;
      }
      case "cancelScheduled": cancel(activity, (String) value); return JSONObject.NULL;
      case "cancelAllScheduled":
        for (String key : storage(activity).getAll().keySet())
          if (key.startsWith("pending:")) cancel(activity, key.substring("pending:".length()));
        return JSONObject.NULL;
      case "getPresented": {
        JSONArray list = new JSONArray();
        for (StatusBarNotification notification : notifications.getActiveNotifications()) {
          String json = notification.getNotification().extras.getString(PAYLOAD);
          if (json != null) list.put(new JSONObject(json));
        }
        return list;
      }
      case "dismiss":
        notifications.cancel((String) value, 0);
        storage(activity).edit().remove("response:" + value).apply();
        return JSONObject.NULL;
      case "dismissAll":
        notifications.cancelAll();
        SharedPreferences.Editor cleared = storage(activity).edit();
        for (String key : storage(activity).getAll().keySet())
          if (key.startsWith("response:")) cleared.remove(key);
        cleared.apply();
        return JSONObject.NULL;
      case "present": {
        JSONObject input = (JSONObject) value;
        JSONObject behavior = input.getJSONObject("behavior");
        Delivery delivery = deliveries.remove(input.getString("requestId"));
        if (delivery != null && (behavior.optBoolean("shouldShowBanner") ||
            behavior.optBoolean("shouldShowList"))) {
          post(delivery, behavior.optBoolean("shouldPlaySound"), behavior.optBoolean("shouldSetBadge"));
        }
        return JSONObject.NULL;
      }
      default: throw new IllegalArgumentException("Unknown notification operation");
    }
  }

  private static Object channelRecord(NotificationChannel channel) throws JSONException {
    if (channel == null) return JSONObject.NULL;
    JSONArray pattern = new JSONArray();
    long[] vibration = channel.getVibrationPattern();
    if (vibration != null) for (long delay : vibration) pattern.put(delay);
    return new JSONObject().put("id", channel.getId()).put("name", channel.getName().toString())
        .put("importance", channel.getImportance())
        .put("description", channel.getDescription())
        .put("sound", channel.getSound() != null).put("showBadge", channel.canShowBadge())
        .put("vibrationPattern", vibration == null ? null : pattern);
  }

  private static String schedule(Context context, JSONObject request) throws JSONException {
    String id = request.optString("identifier", UUID.randomUUID().toString());
    if (id.isEmpty()) throw new IllegalArgumentException("A notification identifier must be non-empty");
    JSONObject trigger = request.getJSONObject("trigger");
    long now = System.currentTimeMillis();
    long when;
    long interval = 0;
    String kind = trigger.getString("type");
    if (kind.equals("date")) {
      when = trigger.getLong("date");
    } else {
      double seconds = trigger.getDouble("seconds");
      if (!Double.isFinite(seconds) || seconds < 0 || seconds > (Long.MAX_VALUE - now) / 1000.0)
        throw new IllegalArgumentException("Notification delay is out of range");
      long delay = (long) (seconds * 1000);
      if (trigger.optBoolean("repeats")) {
        if (delay < 60_000) throw new IllegalArgumentException("Repeating notifications require 60 seconds");
        interval = delay;
      }
      when = now + delay;
    }
    String channel = trigger.optString("channelId", DEFAULT_CHANNEL);
    trigger.remove("channelId");
    request.put("identifier", id);
    cancel(context, id);
    if (when <= now && interval == 0) deliver(context, request, channel);
    else {
      JSONObject schedule = new JSONObject().put("request", request).put("channel", channel)
          .put("when", when).put("interval", interval);
      save(context, id, schedule);
      arm(context, id, when);
    }
    return id;
  }

  private static SharedPreferences storage(Context context) {
    return context.getSharedPreferences(STORE, Context.MODE_PRIVATE);
  }

  private static JSONObject read(Context context, String key) throws JSONException {
    String persisted = storage(context).getString(key, null);
    return persisted == null ? null : new JSONObject(persisted);
  }

  // a reboot or a force stop drops every alarm, and before Android 15 only a reboot says so.
  // future schedules arm again, repeats start over from now, and expired one-time ones are dropped
  static void restore(Context context) {
    long now = System.currentTimeMillis();
    for (String key : storage(context).getAll().keySet()) {
      if (!key.startsWith("pending:")) continue;
      try {
        JSONObject schedule = read(context, key);
        if (schedule == null) continue;
        String id = key.substring("pending:".length());
        long when = schedule.getLong("when");
        long interval = schedule.getLong("interval");
        if (when > now) arm(context, id, when);
        else if (interval == 0) cancel(context, id);
        else {
          save(context, id, schedule.put("when", now + interval));
          arm(context, id, now + interval);
        }
      } catch (JSONException failure) {
        android.util.Log.e("One", "Invalid stored notification", failure);
      }
    }
  }

  private static void save(Context context, String id, JSONObject schedule) {
    storage(context).edit().putString("pending:" + id, schedule.toString()).apply();
  }

  private static PendingIntent alarm(Context context, String id, int flags) {
    Intent request = new Intent(context, PeachNotifications.class).setAction(ALARM)
        .setData(new Uri.Builder().scheme("onealarm").authority(context.getPackageName()).appendPath(id).build());
    return PendingIntent.getBroadcast(context, 0, request, PendingIntent.FLAG_IMMUTABLE | flags);
  }

  private static void arm(Context context, String id, long when) {
    AlarmManager alarms = context.getSystemService(AlarmManager.class);
    PendingIntent request = alarm(context, id, PendingIntent.FLAG_UPDATE_CURRENT);
    if (Build.VERSION.SDK_INT < 31 || alarms.canScheduleExactAlarms())
      alarms.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, when, request);
    else alarms.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, when, request);
  }

  private static void cancel(Context context, String id) {
    storage(context).edit().remove("pending:" + id).apply();
    PendingIntent pending = alarm(context, id, PendingIntent.FLAG_NO_CREATE);
    if (pending != null) {
      context.getSystemService(AlarmManager.class).cancel(pending);
      pending.cancel();
    }
  }

  @Override public void onReceive(Context context, Intent intent) {
    try {
      if (TAP.equals(intent.getAction())) {
        takeResponse(context, intent);
      } else if (Intent.ACTION_BOOT_COMPLETED.equals(intent.getAction())) {
        restore(context);
      } else if (ALARM.equals(intent.getAction()) && intent.getData() != null) {
        String id = intent.getData().getLastPathSegment();
        JSONObject schedule = read(context, "pending:" + id);
        if (schedule == null) return;
        long interval = schedule.getLong("interval");
        if (interval == 0) cancel(context, id);
        else {
          long next = System.currentTimeMillis() + interval;
          save(context, id, schedule.put("when", next));
          arm(context, id, next);
        }
        deliver(context, schedule.getJSONObject("request"), schedule.getString("channel"));
      }
    } catch (JSONException failure) {
      android.util.Log.e("One", "Invalid stored notification", failure);
    }
  }

  private static void deliver(Context context, JSONObject request, String channel) throws JSONException {
    NotificationManager notifications = context.getSystemService(NotificationManager.class);
    if (!notifications.areNotificationsEnabled()) return;
    JSONObject delivered = new JSONObject().put("request", request).put("date", System.currentTimeMillis());
    Delivery delivery = new Delivery(context.getApplicationContext(), delivered, channel);
    PeachActivity activity = foreground.get();
    if (activity != null) {
      String requestId = UUID.randomUUID().toString();
      deliveries.put(requestId, delivery);
      if (activity.emitNotification("received", new JSONObject().put("requestId", requestId)
          .put("notification", delivered))) {
        main.postDelayed(() -> {
          Delivery unhandled = deliveries.remove(requestId);
          if (unhandled != null) {
            try {
              post(unhandled, true, true);
            } catch (JSONException failure) {
              android.util.Log.e("One", "Invalid pending notification", failure);
            }
          }
        }, 3_000);
        return;
      }
      deliveries.remove(requestId);
    }
    post(delivery, true, true);
  }

  private static void post(Delivery delivery, boolean sound, boolean badge) throws JSONException {
    Context context = delivery.context;
    String channel = delivery.channel;
    NotificationManager notifications = context.getSystemService(NotificationManager.class);
    if (!notifications.areNotificationsEnabled()) return;
    if (notifications.getNotificationChannel(channel) == null) {
      CharSequence label = DEFAULT_CHANNEL.equals(channel)
          ? context.getApplicationInfo().loadLabel(context.getPackageManager()) : channel;
      notifications.createNotificationChannel(new NotificationChannel(channel, label, NotificationManager.IMPORTANCE_DEFAULT));
    }
    JSONObject delivered = delivery.notification;
    JSONObject request = delivered.getJSONObject("request");
    JSONObject content = request.getJSONObject("content");
    String id = request.getString("identifier");
    Intent launch = context.getPackageManager().getLaunchIntentForPackage(context.getPackageName());
    if (launch == null) throw new IllegalStateException("No app launch activity");
    String token = UUID.randomUUID().toString();
    Uri uri = new Uri.Builder().scheme("onenotification").authority(context.getPackageName())
        .appendPath(id).appendPath(token).build();
    launch.setAction(TAP).setData(uri);
    PendingIntent tap = PendingIntent.getActivity(context, 0, launch,
        PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    JSONObject response = new JSONObject().put("notification", delivered)
        .put("actionIdentifier", "expo.modules.notifications.actions.DEFAULT").put("token", token);
    storage(context).edit().putString("response:" + id, response.toString()).apply();
    PendingIntent delete = PendingIntent.getBroadcast(context, 0,
        new Intent(context, PeachNotifications.class).setAction(TAP).setData(uri),
        PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    Bundle extras = new Bundle();
    extras.putString(PAYLOAD, delivered.toString());
    int icon = context.getApplicationInfo().icon;
    NotificationCompat.Builder builder = new NotificationCompat.Builder(context, channel)
        .setSmallIcon(icon == 0 ? android.R.drawable.ic_dialog_info : icon)
        .setContentTitle(text(content, "title"))
        .setContentText(text(content, "body"))
        .setSubText(text(content, "subtitle"))
        .setSilent(!sound || !content.optBoolean("sound", true))
        .setAutoCancel(true)
        .setContentIntent(tap)
        .setDeleteIntent(delete)
        .addExtras(extras);
    if (badge && !content.isNull("badge")) builder.setNumber(content.optInt("badge"));
    notifications.notify(id, 0, builder.build());
  }

  static JSONObject takeResponse(Context context, Intent intent) throws JSONException {
    if (intent == null || !TAP.equals(intent.getAction()) || intent.getData() == null) return null;
    Uri uri = intent.getData();
    intent.setData(null);
    if (uri.getPathSegments().size() != 2) return null;
    String key = "response:" + uri.getPathSegments().get(0);
    SharedPreferences data = storage(context);
    JSONObject response = read(context, key);
    if (response == null || !response.getString("token").equals(uri.getLastPathSegment())) return null;
    data.edit().remove(key).apply();
    response.remove("token");
    return response;
  }

  // optString reads a JSON null as the word "null"
  private static String text(JSONObject content, String key) {
    return content.isNull(key) ? null : content.optString(key);
  }
}
