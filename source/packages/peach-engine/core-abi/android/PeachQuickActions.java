package dev.peach.core;

import android.app.Activity;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.graphics.drawable.Icon;
import java.util.ArrayList;
import java.util.List;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

// One.QuickActions as launcher app shortcuts: each item is a dynamic shortcut
// that reopens the activity with its id, which arrives as the initial action
// on a cold start and as a listener event otherwise.
final class PeachQuickActions {
  private static final String ACTION = "dev.peach.core.QUICK_ACTION";
  private static final String ID = "one.quickAction";

  private final Activity activity;
  private final BiConsumer<String, String> emit;
  private volatile String initial;

  PeachQuickActions(Activity activity, BiConsumer<String, String> emit) {
    this.activity = activity;
    this.emit = emit;
    initial = id(activity.getIntent());
  }

  // a shortcut tapped while the activity lives
  boolean onNewIntent(Intent intent) {
    String id = id(intent);
    if (id == null) return false;
    emit.accept("@one/QuickActions", JSONObject.quote(id));
    return true;
  }

  String sync(String method, String options) {
    try {
      switch (method) {
        case "getInitialAction":
          return new JSONObject().put("value", initial == null ? JSONObject.NULL : initial).toString();
        case "clearInitialAction":
          initial = null;
          return "{}";
        default:
          return new JSONObject().put("error", "E_NATIVE_SOURCE: Unknown QuickActions method " + method).toString();
      }
    } catch (JSONException failure) {
      return "{\"error\":\"E_QUICK_ACTIONS: QuickActions: invalid native reply\"}";
    }
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) throws JSONException {
    ShortcutManager manager = activity.getSystemService(ShortcutManager.class);
    switch (method) {
      case "setItems": {
        JSONArray items = options.getJSONArray("items");
        List<ShortcutInfo> shortcuts = new ArrayList<>();
        int icon = activity.getApplicationInfo().icon;
        for (int index = 0; index < items.length(); index++) {
          JSONObject item = items.getJSONObject(index);
          String title = item.getString("title");
          String subtitle = item.optString("subtitle", "");
          ShortcutInfo.Builder shortcut = new ShortcutInfo.Builder(activity, item.getString("id"))
              .setShortLabel(title)
              .setLongLabel(subtitle.isEmpty() ? title : subtitle)
              .setRank(index)
              .setIntent(new Intent(ACTION).setClass(activity, activity.getClass())
                  .putExtra(ID, item.getString("id")));
          if (icon != 0) shortcut.setIcon(Icon.createWithResource(activity, icon));
          shortcuts.add(shortcut.build());
        }
        if (shortcuts.size() > manager.getMaxShortcutCountPerActivity()) {
          reply.accept(null, "E_QUICK_ACTIONS: QuickActions.setItems: at most "
              + manager.getMaxShortcutCountPerActivity() + " items fit on this launcher");
          return;
        }
        if (!manager.setDynamicShortcuts(shortcuts)) {
          reply.accept(null, "E_QUICK_ACTIONS: QuickActions.setItems: the launcher is rate limiting updates");
          return;
        }
        reply.accept("null", null);
        return;
      }
      case "getItems": {
        JSONArray items = new JSONArray();
        List<ShortcutInfo> shortcuts = new ArrayList<>(manager.getDynamicShortcuts());
        shortcuts.sort((a, b) -> Integer.compare(a.getRank(), b.getRank()));
        for (ShortcutInfo shortcut : shortcuts) {
          JSONObject item = new JSONObject().put("id", shortcut.getId())
              .put("title", String.valueOf(shortcut.getShortLabel()));
          CharSequence subtitle = shortcut.getLongLabel();
          if (subtitle != null && !subtitle.toString().equals(item.getString("title")))
            item.put("subtitle", subtitle.toString());
          items.put(item);
        }
        reply.accept(items.toString(), null);
        return;
      }
      default:
        reply.accept(null, "E_NATIVE_SOURCE: Unknown QuickActions method " + method);
    }
  }

  private static String id(Intent intent) {
    return intent != null && ACTION.equals(intent.getAction()) ? intent.getStringExtra(ID) : null;
  }
}
