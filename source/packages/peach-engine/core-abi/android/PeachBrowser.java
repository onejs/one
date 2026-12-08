package dev.peach.core;

import android.content.ComponentName;
import android.content.Intent;
import android.graphics.Color;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import androidx.activity.result.ActivityResultLauncher;
import androidx.browser.auth.AuthTabColorSchemeParams;
import androidx.browser.auth.AuthTabIntent;
import androidx.browser.customtabs.CustomTabColorSchemeParams;
import androidx.browser.customtabs.CustomTabsClient;
import androidx.browser.customtabs.CustomTabsIntent;
import androidx.browser.customtabs.CustomTabsServiceConnection;
import androidx.browser.customtabs.CustomTabsSession;
import java.util.ArrayList;
import java.util.List;
import java.util.Objects;
import java.util.function.BiConsumer;
import java.util.function.Consumer;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachBrowser {
  private final PeachActivity activity;
  private final ActivityResultLauncher<Intent> authLauncher;
  private final Handler handler = new Handler(Looper.getMainLooper());
  private final List<Consumer<CustomTabsClient>> waiting = new ArrayList<>();
  private String browserPackage;
  private CustomTabsServiceConnection service;
  private CustomTabsClient client;
  private CustomTabsSession session;
  private BiConsumer<String, String> authReply;
  private Uri redirect;
  private boolean browserInForeground;
  private boolean authenticatingInCustomTab;

  PeachBrowser(PeachActivity activity) {
    this.activity = activity;
    authLauncher = AuthTabIntent.registerActivityResultLauncher(activity, result -> {
      if (authReply == null || authenticatingInCustomTab) return;
      if (result.resultCode == AuthTabIntent.RESULT_OK && matches(result.resultUri)) {
        finishAuth("success", result.resultUri);
      } else {
        finishAuth("cancel", null);
      }
    });
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) {
    try {
      switch (method) {
        case "open":
          open(webPage(options), options);
          reply.accept(result("opened", null), null);
          return;
        case "openAuthSession":
          authenticate(webPage(options), options, reply);
          return;
        case "dismissAuthSession":
          finishAuth("dismiss", null);
          reply.accept("null", null);
          return;
        case "warmup":
          ensureClient(options, ready -> reply.accept(Boolean.toString(ready != null && ready.warmup(0)), null));
          return;
        case "mayLaunchUrl": {
          Uri url = webPage(options);
          ensureClient(options, ready -> {
            if (ready != null && session == null) session = ready.newSession(null);
            reply.accept(Boolean.toString(session != null && session.mayLaunchUrl(url, null, null)), null);
          });
          return;
        }
        default:
          reply.accept(null, "E_NATIVE_SOURCE: Unknown Browser method");
      }
    } catch (Exception failure) {
      reply.accept(null, "E_BROWSER_OPEN: Browser." + method + ": " + failure.getMessage());
    }
  }

  private static Uri webPage(JSONObject options) throws JSONException {
    Uri url = Uri.parse(options.getString("url")).normalizeScheme();
    if (!("http".equals(url.getScheme()) || "https".equals(url.getScheme())) || url.getHost() == null)
      throw new IllegalArgumentException("expected an HTTP or HTTPS URL");
    return url;
  }

  private static String optional(JSONObject options, String key) {
    return options.isNull(key) ? null : options.optString(key);
  }

  private static int scheme(JSONObject options) {
    switch (options.optString("colorScheme")) {
      case "light": return CustomTabsIntent.COLOR_SCHEME_LIGHT;
      case "dark": return CustomTabsIntent.COLOR_SCHEME_DARK;
      default: return CustomTabsIntent.COLOR_SCHEME_SYSTEM;
    }
  }

  private static Integer color(JSONObject options, String key) {
    String value = optional(options, key);
    if (value == null) return null;
    try {
      return Color.parseColor(value);
    } catch (IllegalArgumentException invalidColor) {
      return null;
    }
  }

  private void open(Uri url, JSONObject options) {
    String selected = optional(options, "browserPackage");
    CustomTabsIntent.Builder builder = session != null &&
        (selected == null || selected.equals(browserPackage))
        ? new CustomTabsIntent.Builder(session) : new CustomTabsIntent.Builder();
    CustomTabColorSchemeParams.Builder palette = new CustomTabColorSchemeParams.Builder();
    Integer toolbar = color(options, "toolbarColor");
    Integer secondary = color(options, "secondaryToolbarColor");
    if (toolbar != null) palette.setToolbarColor(toolbar);
    if (secondary != null) palette.setSecondaryToolbarColor(secondary);
    CustomTabsIntent tab = builder.setColorScheme(scheme(options)).setDefaultColorSchemeParams(palette.build())
        .setShowTitle(options.optBoolean("showTitle")).build();
    if (selected != null) tab.intent.setPackage(selected);
    tab.launchUrl(activity, url);
  }

  private void authenticate(Uri url, JSONObject options, BiConsumer<String, String> reply) {
    if (authReply != null || browserInForeground) {
      reply.accept(result("locked", null), null);
      return;
    }
    String target = optional(options, "redirectUrl");
    Uri expected = target == null ? null : Uri.parse(target).normalizeScheme();
    if (expected != null && (expected.getScheme() == null || "http".equals(expected.getScheme())))
      throw new IllegalArgumentException("expected a custom-scheme or HTTPS redirect URL");
    String selected = optional(options, "browserPackage");
    if (selected == null) selected = CustomTabsClient.getPackageName(activity, null);
    boolean authTab = expected != null && selected != null && CustomTabsClient.isAuthTabSupported(activity, selected);
    if (options.optBoolean("preferEphemeralSession") &&
        (!authTab || !CustomTabsClient.isEphemeralBrowsingSupported(activity, selected)))
      throw new IllegalStateException("the selected browser has no ephemeral authentication session");
    if (expected != null && "https".equals(expected.getScheme()) && expected.getHost() == null)
      throw new IllegalArgumentException("HTTPS redirect URL has no host");
    authReply = reply;
    redirect = expected;
    authenticatingInCustomTab = !authTab;
    try {
      if (!authTab) {
        open(url, options);
        return;
      }
      AuthTabColorSchemeParams.Builder palette = new AuthTabColorSchemeParams.Builder();
      Integer toolbar = color(options, "toolbarColor");
      if (toolbar != null) palette.setToolbarColor(toolbar);
      AuthTabIntent tab = new AuthTabIntent.Builder().setColorScheme(scheme(options))
          .setDefaultColorSchemeParams(palette.build())
          .setEphemeralBrowsingEnabled(options.optBoolean("preferEphemeralSession")).build();
      tab.intent.setPackage(selected);
      if ("https".equals(expected.getScheme())) {
        String path = expected.getPath();
        tab.launch(authLauncher, url, expected.getHost(), path == null || path.isEmpty() ? "/" : path);
      } else {
        tab.launch(authLauncher, url, expected.getScheme());
      }
    } catch (RuntimeException failure) {
      authReply = null;
      redirect = null;
      authenticatingInCustomTab = false;
      throw failure;
    }
  }

  private boolean matches(Uri actual) {
    if (redirect == null || actual == null ||
        !Objects.equals(redirect.getScheme(), actual.normalizeScheme().getScheme())) return false;
    return (redirect.getHost() == null || redirect.getHost().equalsIgnoreCase(actual.getHost())) &&
        redirect.getPort() == actual.getPort() &&
        (redirect.getPath() == null || Objects.equals(redirect.getPath(), actual.getPath()));
  }

  boolean onNewIntent(Intent intent) {
    Uri uri = intent.getData();
    if (authReply == null || !authenticatingInCustomTab || !matches(uri)) return false;
    finishAuth("success", uri);
    return true;
  }

  void onPause() {
    if (authReply != null) browserInForeground = true;
  }

  void onResume() {
    if (browserInForeground && authenticatingInCustomTab) finishAuth("cancel", null);
    browserInForeground = false;
  }

  private void finishAuth(String type, Uri uri) {
    BiConsumer<String, String> pending = authReply;
    authReply = null;
    redirect = null;
    if (pending != null) pending.accept(result(type, uri), null);
  }

  private static String result(String type, Uri uri) {
    return "{\"type\":" + JSONObject.quote(type) +
        (uri == null ? "" : ",\"url\":" + JSONObject.quote(uri.toString())) + "}";
  }

  private void ensureClient(JSONObject options, Consumer<CustomTabsClient> ready) {
    String requested = optional(options, "browserPackage");
    String target = requested == null ? CustomTabsClient.getPackageName(activity, null) : requested;
    if (target == null) {
      ready.accept(null);
      return;
    }
    if (target.equals(browserPackage) && client != null) {
      ready.accept(client);
      return;
    }
    if (service != null && target.equals(browserPackage)) {
      waiting.add(ready);
      return;
    }
    disconnect();
    browserPackage = target;
    waiting.add(ready);
    CustomTabsServiceConnection next = new CustomTabsServiceConnection() {
      @Override public void onCustomTabsServiceConnected(ComponentName name, CustomTabsClient connected) {
        if (service != this) return;
        client = connected;
        completeWaiting(connected);
      }

      @Override public void onServiceDisconnected(ComponentName name) {
        if (service == this) disconnect();
      }
    };
    if (!CustomTabsClient.bindCustomTabsService(activity, target, next)) {
      browserPackage = null;
      completeWaiting(null);
      return;
    }
    service = next;
    handler.postDelayed(() -> {
      if (service == next && client == null) disconnect();
    }, 3000);
  }

  private void completeWaiting(CustomTabsClient result) {
    List<Consumer<CustomTabsClient>> pending = new ArrayList<>(waiting);
    waiting.clear();
    for (Consumer<CustomTabsClient> ready : pending) ready.accept(result);
  }

  private void disconnect() {
    if (service != null) activity.unbindService(service);
    service = null;
    client = null;
    session = null;
    browserPackage = null;
    completeWaiting(null);
  }

  void close() {
    finishAuth("cancel", null);
    disconnect();
    handler.removeCallbacksAndMessages(null);
  }
}
