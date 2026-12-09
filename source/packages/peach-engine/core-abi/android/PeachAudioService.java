package dev.peach.core;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.IBinder;

// holds the process in the foreground while background audio plays. the app
// shell declares it with the mediaPlayback type only under
// native.app.audio.background.
public final class PeachAudioService extends Service {
  private static final String CHANNEL = "one-native-audio";
  private static final int NOTIFICATION = 0x0A01;
  private static final String STOP = "one.audio.STOP";
  private static final String TITLE = "one.audio.TITLE";

  static void start(Context context, String title) {
    try {
      context.startForegroundService(new Intent(context, PeachAudioService.class).putExtra(TITLE, title));
    } catch (RuntimeException refused) {
      // newer releases refuse starts from the background; playback continues without it
    }
  }

  static void stop(Context context) {
    try {
      context.startService(new Intent(context, PeachAudioService.class).setAction(STOP));
    } catch (RuntimeException refused) {
    }
  }

  @Override public IBinder onBind(Intent intent) { return null; }

  @Override public int onStartCommand(Intent intent, int flags, int startId) {
    // a stop can arrive while the foreground promotion is still owed
    String title = intent == null ? null : intent.getStringExtra(TITLE);
    NotificationManager manager = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
    manager.createNotificationChannel(
        new NotificationChannel(CHANNEL, "Audio playback", NotificationManager.IMPORTANCE_LOW));
    Notification notification = new Notification.Builder(this, CHANNEL)
        .setContentTitle(title == null ? "Audio playing" : title)
        .setContentText(getApplicationInfo().loadLabel(getPackageManager()))
        .setSmallIcon(android.R.drawable.ic_media_play)
        .setOngoing(true)
        .build();
    startForeground(NOTIFICATION, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
    if (intent != null && STOP.equals(intent.getAction())) {
      stopForeground(STOP_FOREGROUND_REMOVE);
      stopSelf();
      return START_NOT_STICKY;
    }
    return START_STICKY;
  }
}
