package dev.peach.core;

import android.content.Context;
import java.util.function.BiConsumer;
import java.util.function.BooleanSupplier;

// an app without native.app.android.googleMapsApiKey has no maps SDK; UI.Map
// reports that before it mounts, so this view is never created
final class PeachMap extends PeachMount.MapHost {
  PeachMap(Context context, Runnable takeNativeTouch, BooleanSupplier canStartTouch,
           BiConsumer<String, String> events) {
    super(context, takeNativeTouch, canStartTouch);
    throw new IllegalStateException("UI.Map needs native.app.android.googleMapsApiKey");
  }

  @Override void configure(PeachMount.MapProps props) {}

  @Override void close() {}
}
