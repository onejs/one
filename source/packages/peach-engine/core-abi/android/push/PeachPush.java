package dev.peach.core;

import com.google.firebase.FirebaseApp;
import com.google.firebase.installations.FirebaseInstallations;
import com.google.firebase.messaging.FirebaseMessaging;

final class PeachPush {
  static boolean register(PeachActivity activity) {
    if (FirebaseApp.getApps(activity).isEmpty()) return false;
    FirebaseInstallations.getInstance().getToken(false)
        .onSuccessTask(ignored -> FirebaseMessaging.getInstance().getToken())
        .addOnCompleteListener(task -> {
          if (task.isSuccessful() && task.getResult() != null) {
            PeachNotifications.emitPushEvent(activity, "pushRegistration", task.getResult(), null);
          } else {
            Exception failure = task.getException();
            String message = failure == null ? "FCM returned an empty token" : failure.getMessage();
            PeachNotifications.emitPushEvent(activity, "pushRegistration", null, message);
          }
        });
    return true;
  }
}
