package dev.peach.core;

import android.content.ComponentName;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.os.Build;
import java.util.ArrayList;
import java.util.List;
import java.util.function.BiConsumer;
import org.json.JSONObject;

final class PeachAppIcon {
  private final PackageManager manager;
  private final String packageName;
  private final List<ActivityInfo> aliases = new ArrayList<>();
  private final ActivityInfo primary;

  PeachAppIcon(PeachActivity activity) {
    manager = activity.getPackageManager();
    packageName = activity.getPackageName();
    PackageInfo archive = manager.getPackageArchiveInfo(
        activity.getApplicationInfo().sourceDir, PackageManager.GET_ACTIVITIES);
    ActivityInfo defaultAlias = null;
    if (archive != null && archive.activities != null) {
      for (ActivityInfo candidate : archive.activities) {
        if (!"dev.peach.core.OneIconLauncherActivity".equals(candidate.targetActivity)) continue;
        aliases.add(candidate);
        if (candidate.enabled) defaultAlias = candidate;
      }
    }
    primary = defaultAlias;
  }

  private ComponentName component(ActivityInfo alias) {
    return new ComponentName(packageName, alias.name);
  }

  private boolean selected(ActivityInfo alias) {
    int state = manager.getComponentEnabledSetting(component(alias));
    return state == PackageManager.COMPONENT_ENABLED_STATE_ENABLED ||
        (state == PackageManager.COMPONENT_ENABLED_STATE_DEFAULT && alias.enabled);
  }

  private String name(ActivityInfo alias) {
    return alias.name.substring(packageName.length() + 1);
  }

  void call(String method, JSONObject options, boolean resumed, BiConsumer<String, String> reply) {
    boolean supported = primary != null && aliases.size() > 1;
    switch (method) {
      case "isSupported":
        reply.accept(Boolean.toString(supported), null);
        break;
      case "getCurrentName":
        for (ActivityInfo alias : aliases) {
          if (alias != primary && selected(alias)) {
            reply.accept(JSONObject.quote(name(alias)), null);
            return;
          }
        }
        reply.accept("null", null);
        break;
      case "setIcon": {
        if (!supported) {
          reply.accept(null, "E_APP_ICON_UNAVAILABLE: AppIcon.setIcon: alternate icons are unavailable");
          return;
        }
        String requested = options.isNull("name") ? null : options.optString("name");
        ActivityInfo desired = requested == null ? primary : null;
        if (requested != null) {
          for (ActivityInfo alias : aliases) {
            if (alias != primary && name(alias).equals(requested)) desired = alias;
          }
        }
        if (desired == null) {
          reply.accept(null, "E_APP_ICON_INPUT: AppIcon.setIcon: unknown alternate icon " + requested);
          return;
        }
        if (!resumed) {
          reply.accept(null, "E_APP_ICON_INACTIVE: AppIcon.setIcon: app must be active");
          return;
        }
        try {
          select(desired);
          reply.accept("null", null);
        } catch (RuntimeException failure) {
          reply.accept(null, "E_APP_ICON_CHANGE: AppIcon.setIcon: " + failure.getMessage());
        }
        break;
      }
      default:
        reply.accept(null, "E_NATIVE_SOURCE: Unknown AppIcon method");
    }
  }

  private void select(ActivityInfo desired) {
    int enabled = PackageManager.COMPONENT_ENABLED_STATE_ENABLED;
    int disabled = PackageManager.COMPONENT_ENABLED_STATE_DISABLED;
    int flags = PackageManager.DONT_KILL_APP;
    if (Build.VERSION.SDK_INT >= 33) {
      List<PackageManager.ComponentEnabledSetting> changes = new ArrayList<>();
      for (ActivityInfo alias : aliases) {
        if (selected(alias) != (alias == desired)) {
          changes.add(new PackageManager.ComponentEnabledSetting(
              component(alias), alias == desired ? enabled : disabled, flags));
        }
      }
      if (!changes.isEmpty()) manager.setComponentEnabledSettings(changes);
      return;
    }
    if (!selected(desired)) manager.setComponentEnabledSetting(component(desired), enabled, flags);
    for (ActivityInfo alias : aliases) {
      if (alias != desired && selected(alias))
        manager.setComponentEnabledSetting(component(alias), disabled, flags);
    }
  }
}
