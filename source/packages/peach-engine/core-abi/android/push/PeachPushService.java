package dev.peach.core;

import com.google.firebase.messaging.FirebaseMessagingService;
import com.google.firebase.messaging.RemoteMessage;
import java.util.LinkedHashMap;
import java.util.Map;

public final class PeachPushService extends FirebaseMessagingService {
  @Override public void onNewToken(String token) {
    PeachNotifications.pushToken(token);
  }

  @Override public void onMessageReceived(RemoteMessage message) {
    Map<String, String> data = new LinkedHashMap<>(message.getData());
    RemoteMessage.Notification notification = message.getNotification();
    String title = data.remove("title");
    String body = data.remove("body");
    String channel = data.remove("channelId");
    if (notification != null) {
      title = notification.getTitle();
      body = notification.getBody();
      channel = notification.getChannelId();
    }
    PeachNotifications.push(this, message.getMessageId(), title, body, channel, data);
  }
}
