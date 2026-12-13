package dev.peach.core;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.BatteryManager;
import android.os.PowerManager;
import androidx.core.content.ContextCompat;
import java.util.function.BiConsumer;

final class PeachBattery extends BroadcastReceiver {
  private final Context context;
  private final BiConsumer<String, String> emit;
  private final IntentFilter battery = new IntentFilter(Intent.ACTION_BATTERY_CHANGED);
  private boolean listening;
  private String previous;

  PeachBattery(Context context, BiConsumer<String, String> emit) {
    this.context = context;
    this.emit = emit;
  }

  private String power(Intent intent) {
    int scale = intent == null ? 0 : intent.getIntExtra(BatteryManager.EXTRA_SCALE, 0);
    int level = intent == null ? -1 : intent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
    String state;
    switch (intent == null ? 0 : intent.getIntExtra(BatteryManager.EXTRA_STATUS, 0)) {
      case BatteryManager.BATTERY_STATUS_CHARGING: state = "charging"; break;
      case BatteryManager.BATTERY_STATUS_FULL: state = "full"; break;
      case BatteryManager.BATTERY_STATUS_DISCHARGING: state = "unplugged"; break;
      case BatteryManager.BATTERY_STATUS_NOT_CHARGING: state = "notCharging"; break;
      default: state = "unknown";
    }
    boolean lowPower = context.getSystemService(PowerManager.class).isPowerSaveMode();
    return "{\"batteryLevel\":" + (level < 0 || scale <= 0 ? -1 : (double) level / scale)
        + ",\"batteryState\":\"" + state + "\",\"lowPowerMode\":" + lowPower + "}";
  }

  @Override public void onReceive(Context context, Intent intent) {
    String next = power(Intent.ACTION_BATTERY_CHANGED.equals(intent.getAction())
        ? intent : context.registerReceiver(null, battery));
    if (!next.equals(previous)) emit.accept("@one/Battery", next);
    previous = next;
  }

  void call(String method, BiConsumer<String, String> reply) {
    switch (method) {
      case "getPowerState": reply.accept(power(context.registerReceiver(null, battery)), null); return;
      case "listen":
        if (!listening) {
          IntentFilter filter = new IntentFilter(battery);
          filter.addAction(PowerManager.ACTION_POWER_SAVE_MODE_CHANGED);
          ContextCompat.registerReceiver(context, this, filter, ContextCompat.RECEIVER_NOT_EXPORTED);
          listening = true;
        }
        break;
      case "unlisten": close(); break;
      default: throw new IllegalArgumentException(method);
    }
    reply.accept("null", null);
  }

  void close() {
    if (listening) context.unregisterReceiver(this);
    previous = null;
    listening = false;
  }
}
