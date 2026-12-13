package dev.peach.core;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.IBinder;

// holds the process in the foreground while background audio plays or a
// background location watch runs. the app shell declares it with the
// mediaPlayback type under native.app.audio.background and the location type
// under native.app.location.background.
public final class PeachForegroundService extends Service {
  static final int AUDIO = ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK;
  static final int LOCATION = ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION;
  private static final String CHANNEL = "one-native-audio";
  private static final String LOCATION_CHANNEL = "one-native-location";
  private static final int NOTIFICATION = 0x0A01;
  private static int types;
  // the types of the latest start, which a promotion owed to a stop declares
  private static int started;
  private static String audioTitle;

  static synchronized void start(Context context, int type, String title) {
    if (type == AUDIO) audioTitle = title;
    types |= type;
    started = types;
    try {
      context.startForegroundService(new Intent(context, PeachForegroundService.class));
    } catch (RuntimeException refused) {
      // newer releases refuse starts from the background; the work continues without it
    }
  }

  static synchronized void stop(Context context, int type) {
    if ((types & type) == 0) return;
    types &= ~type;
    try {
      context.startService(new Intent(context, PeachForegroundService.class));
    } catch (RuntimeException refused) {
    }
  }

  @Override public IBinder onBind(Intent intent) { return null; }

  // a stop can arrive while the foreground promotion is still owed, so every
  // start promotes before it checks whether any work is left
  @Override public int onStartCommand(Intent intent, int flags, int startId) {
    int active, promoted;
    String title;
    synchronized (PeachForegroundService.class) {
      active = types;
      promoted = started;
      title = audioTitle;
    }
    boolean audio = (active & AUDIO) != 0;
    String channel = audio ? CHANNEL : LOCATION_CHANNEL;
    NotificationManager manager = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
    manager.createNotificationChannel(new NotificationChannel(channel,
        audio ? "Audio playback" : "Location", NotificationManager.IMPORTANCE_LOW));
    Notification notification = new Notification.Builder(this, channel)
        .setContentTitle(audio ? (title == null ? "Audio playing" : title) : "Using location")
        .setContentText(getApplicationInfo().loadLabel(getPackageManager()))
        .setSmallIcon(audio ? android.R.drawable.ic_media_play : android.R.drawable.ic_menu_mylocation)
        .setOngoing(true)
        .build();
    startForeground(NOTIFICATION, notification, active == 0 ? promoted : active);
    if (active == 0) {
      stopForeground(STOP_FOREGROUND_REMOVE);
      stopSelf();
      return START_NOT_STICKY;
    }
    return START_STICKY;
  }
}
