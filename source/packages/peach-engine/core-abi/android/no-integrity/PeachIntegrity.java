package dev.peach.core;

import android.content.Context;
import java.util.function.BiConsumer;

// an app without native.app.android.cloudProjectNumber links no Play Integrity
// library, so DeviceCheck reads unavailable
final class PeachIntegrity {
  PeachIntegrity(Context context) {}

  boolean available() {
    return false;
  }

  void token(BiConsumer<String, String> reply) {
    reply.accept(null, "E_DEVICE_ATTESTATION_UNAVAILABLE: DeviceCheck needs native.app.android.cloudProjectNumber");
  }
}
