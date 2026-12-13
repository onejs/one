package dev.peach.core;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import java.util.function.BiConsumer;

final class PeachNetwork extends ConnectivityManager.NetworkCallback {
  private final ConnectivityManager manager;
  private final BiConsumer<String, String> emit;
  private boolean listening;
  private String previous;

  PeachNetwork(Context context, BiConsumer<String, String> emit) {
    manager = context.getSystemService(ConnectivityManager.class);
    this.emit = emit;
  }

  private static String state(NetworkCapabilities caps) {
    String type = caps == null ? "none"
        : caps.hasTransport(NetworkCapabilities.TRANSPORT_VPN) ? "vpn"
        : caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) ? "wifi"
        : caps.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR) ? "cellular"
        : caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET) ? "ethernet"
        : caps.hasTransport(NetworkCapabilities.TRANSPORT_BLUETOOTH) ? "bluetooth" : "other";
    boolean reachable = caps != null && caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED);
    return "{\"type\":\"" + type + "\",\"isConnected\":" + (caps != null)
        + ",\"isInternetReachable\":" + reachable + "}";
  }

  @Override public void onCapabilitiesChanged(Network network, NetworkCapabilities caps) {
    String next = state(caps);
    if (!next.equals(previous)) emit.accept("@one/Network", next);
    previous = next;
  }

  @Override public void onLost(Network network) { onCapabilitiesChanged(network, null); }

  void call(String method, BiConsumer<String, String> reply) {
    switch (method) {
      case "getState":
        reply.accept(state(manager.getNetworkCapabilities(manager.getActiveNetwork())), null);
        return;
      case "listen":
        if (!listening) {
          manager.registerDefaultNetworkCallback(this, new android.os.Handler(android.os.Looper.getMainLooper()));
          listening = true;
        }
        break;
      case "unlisten": close(); break;
      default: throw new IllegalArgumentException(method);
    }
    reply.accept("null", null);
  }

  void close() {
    if (listening) manager.unregisterNetworkCallback(this);
    previous = null;
    listening = false;
  }
}
