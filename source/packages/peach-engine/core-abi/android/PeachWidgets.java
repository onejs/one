package dev.peach.core;

import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.style.StyleSpan;
import android.text.style.TypefaceSpan;
import android.util.TypedValue;
import android.view.Gravity;
import android.widget.RemoteViews;
import java.util.UUID;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

// the home screen widget for one/widgets: the latest write, either the
// title, value and subtitle record or a WidgetUI layout, drawn as RemoteViews
// the way the iOS widget extension draws it. a button queues its action
// without opening the app.
public final class PeachWidgets extends AppWidgetProvider {
  private static final String PREFERENCES = "one.widgets";
  private static final String TAP = "dev.peach.core.WIDGET_ACTION";
  private static BiConsumer<String, String> emit;
  private static boolean observing;
  private static int requests;

  static void attach(BiConsumer<String, String> events) {
    emit = events;
  }

  static void detach() {
    emit = null;
    observing = false;
  }

  @Override public void onUpdate(Context context, AppWidgetManager manager, int[] ids) {
    RemoteViews views = render(context);
    for (int id : ids) manager.updateAppWidget(id, views);
  }

  @Override public void onReceive(Context context, Intent intent) {
    if (!TAP.equals(intent.getAction())) {
      super.onReceive(context, intent);
      return;
    }
    try {
      JSONObject action = new JSONObject().put("id", UUID.randomUUID().toString())
          .put("action", intent.getStringExtra("action"))
          .put("value", intent.hasExtra("value") ? intent.getStringExtra("value") : JSONObject.NULL)
          .put("timestampMs", System.currentTimeMillis());
      SharedPreferences preferences = context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
      JSONArray queued = new JSONArray(preferences.getString("actions", "[]")).put(action);
      preferences.edit().putString("actions", queued.toString()).commit();
      if (observing && emit != null) emit.accept("@one/Widgets/actions", action.toString());
    } catch (JSONException impossible) {
      throw new IllegalStateException(impossible);
    }
  }

  static void call(Context context, String method, JSONObject options, BiConsumer<String, String> reply)
      throws JSONException {
    SharedPreferences preferences = context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
    switch (method) {
      case "write": {
        if (context.getResources().getIdentifier("one_widget", "xml", context.getPackageName()) == 0) {
          reply.accept(null, "E_WIDGETS_UNAVAILABLE: Widgets: set native.app.ios.widgets with a home screen family");
          return;
        }
        preferences.edit().putString("data", options.toString()).commit();
        AppWidgetManager manager = AppWidgetManager.getInstance(context);
        int[] ids = manager.getAppWidgetIds(new ComponentName(context, PeachWidgets.class));
        if (ids.length > 0) {
          RemoteViews views = render(context);
          for (int id : ids) manager.updateAppWidget(id, views);
        }
        reply.accept("null", null);
        return;
      }
      case "claimActions": {
        String queued = preferences.getString("actions", "[]");
        preferences.edit().remove("actions").commit();
        reply.accept(queued, null);
        return;
      }
      case "observeActions":
        observing = options.getBoolean("enabled");
        reply.accept("null", null);
        return;
      default:
        reply.accept(null, "E_NATIVE_SOURCE: Unknown Widgets method " + method);
    }
  }

  private static RemoteViews render(Context context) {
    String stored = context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE).getString("data", null);
    RemoteViews root = new RemoteViews(context.getPackageName(), layout(context, "one_widget_root"));
    int container = id(context, "one_widget_container");
    try {
      JSONObject data = stored == null ? new JSONObject() : new JSONObject(stored);
      if (data.has("layout")) {
        root.addView(container, node(context, new JSONObject(data.getString("layout")), "root"));
      } else {
        RemoteViews standard = new RemoteViews(context.getPackageName(), layout(context, "one_widget_default"));
        CharSequence label = context.getApplicationInfo().loadLabel(context.getPackageManager());
        standard.setTextViewText(id(context, "one_widget_title"),
            stored == null ? label : data.optString("title"));
        standard.setTextViewText(id(context, "one_widget_value"), data.optString("value"));
        standard.setTextViewText(id(context, "one_widget_subtitle"), data.optString("subtitle"));
        root.addView(container, standard);
      }
    } catch (JSONException unreadable) {
      // a write that could not be read draws the empty widget
    }
    return root;
  }

  // one WidgetUI node inside a parent of the given type
  private static RemoteViews node(Context context, JSONObject node, String parent) throws JSONException {
    String type = node.getString("type");
    JSONObject style = node.optJSONObject("style");
    if (style == null) style = new JSONObject();
    String alignment = style.optString("alignment", "");
    RemoteViews views;
    int self = id(context, "one_widget_node");
    switch (type) {
      case "text": {
        views = view(context, "one_widget_text");
        views.setTextViewText(self, text(node.optString("text"), style));
        views.setTextViewTextSize(self, TypedValue.COMPLEX_UNIT_DIP, (float) style.optDouble("fontSize", 16));
        if (style.has("lineLimit")) views.setInt(self, "setMaxLines", style.getInt("lineLimit"));
        views.setInt(self, "setGravity", frame(alignment));
        break;
      }
      case "vstack":
      case "hstack":
      case "zstack": {
        boolean vertical = type.equals("vstack");
        views = view(context, "one_widget_" + type);
        int gravity = type.equals("zstack") ? frame(alignment)
            : vertical ? horizontal(alignment, Gravity.START) | Gravity.CENTER_VERTICAL
            : Gravity.CENTER_VERTICAL | Gravity.START;
        if (!type.equals("zstack")) views.setInt(self, "setGravity", gravity);
        JSONArray children = node.optJSONArray("children");
        float spacing = (float) style.optDouble("spacing", 8);
        for (int index = 0; children != null && index < children.length(); index++) {
          RemoteViews child = node(context, children.getJSONObject(index), type);
          if (type.equals("zstack")) {
            views.addView(self, cell(context, child, gravity));
            continue;
          }
          if (index > 0 && spacing > 0) {
            RemoteViews gap = view(context, "one_widget_gap");
            int size = px(context, spacing);
            gap.setViewLayoutWidth(self, vertical ? 0 : size, TypedValue.COMPLEX_UNIT_PX);
            gap.setViewLayoutHeight(self, vertical ? size : 0, TypedValue.COMPLEX_UNIT_PX);
            views.addView(self, gap);
          }
          views.addView(self, child);
        }
        break;
      }
      case "spacer":
        views = view(context, "one_widget_spacer");
        break;
      case "divider":
        views = view(context, parent.equals("hstack") ? "one_widget_divider_vertical" : "one_widget_divider");
        break;
      case "progress":
      case "gauge": {
        views = view(context, "one_widget_" + type);
        double total = node.optDouble("total", 1);
        double value = node.optDouble("value", 0);
        views.setProgressBar(self, 1000, (int) Math.round(Math.max(0, Math.min(1, value / total)) * 1000), false);
        if (style.has("color"))
          views.setColorStateList(self, "setProgressTintList", ColorStateList.valueOf(Color.parseColor(style.getString("color"))));
        break;
      }
      case "circle":
      case "rectangle":
      case "rounded-rectangle": {
        views = view(context, type.equals("circle") ? "one_widget_circle" : "one_widget_rectangle");
        if (node.has("fill"))
          views.setColorStateList(self, "setBackgroundTintList", ColorStateList.valueOf(Color.parseColor(node.getString("fill"))));
        if (type.equals("rounded-rectangle")) {
          views.setViewOutlinePreferredRadius(self, (float) node.optDouble("cornerRadius", 8), TypedValue.COMPLEX_UNIT_DIP);
          views.setBoolean(self, "setClipToOutline", true);
        }
        break;
      }
      case "link":
      case "button": {
        views = view(context, "one_widget_zstack");
        JSONArray children = node.optJSONArray("children");
        for (int index = 0; children != null && index < children.length(); index++)
          views.addView(self, cell(context, node(context, children.getJSONObject(index), "zstack"), Gravity.CENTER));
        Intent intent = type.equals("link")
            ? new Intent(Intent.ACTION_VIEW, Uri.parse(node.getString("url"))).setPackage(context.getPackageName())
            : new Intent(TAP).setClass(context, PeachWidgets.class).putExtra("action", node.getString("action"));
        if (type.equals("button") && node.has("value")) intent.putExtra("value", node.getString("value"));
        int request = ++requests;
        views.setOnClickPendingIntent(self, type.equals("link")
            ? PendingIntent.getActivity(context, request, intent, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT)
            : PendingIntent.getBroadcast(context, request, intent, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT));
        break;
      }
      default:
        throw new JSONException("unknown widget node " + type);
    }
    if (style.has("color") && type.equals("text")) views.setTextColor(self, Color.parseColor(style.getString("color")));
    if (style.has("backgroundColor"))
      views.setInt(self, "setBackgroundColor", Color.parseColor(style.getString("backgroundColor")));
    int padding = px(context, (float) style.optDouble("padding", 0));
    if (padding > 0) views.setViewPadding(self, padding, padding, padding, padding);
    if (style.has("width"))
      views.setViewLayoutWidth(self, px(context, (float) style.getDouble("width")) + 2 * padding, TypedValue.COMPLEX_UNIT_PX);
    if (style.has("height"))
      views.setViewLayoutHeight(self, px(context, (float) style.getDouble("height")) + 2 * padding, TypedValue.COMPLEX_UNIT_PX);
    if (style.has("opacity")) views.setFloat(self, "setAlpha", (float) style.getDouble("opacity"));
    if (style.has("borderRadius")) {
      views.setViewOutlinePreferredRadius(self, (float) style.getDouble("borderRadius"), TypedValue.COMPLEX_UNIT_DIP);
      views.setBoolean(self, "setClipToOutline", true);
    }
    return views;
  }

  // a full-size cell that places one stacked child, as ZStack alignment does
  private static RemoteViews cell(Context context, RemoteViews child, int gravity) {
    RemoteViews cell = view(context, "one_widget_cell");
    int self = id(context, "one_widget_node");
    cell.setInt(self, "setGravity", gravity);
    cell.addView(self, child);
    return cell;
  }

  private static CharSequence text(String text, JSONObject style) {
    SpannableString spanned = new SpannableString(text);
    String design = style.optString("fontDesign", "default");
    String family = design.equals("serif") ? "serif" : design.equals("monospaced") ? "monospace" : null;
    String weight = style.optString("fontWeight", "regular");
    if (weight.equals("bold")) spanned.setSpan(new StyleSpan(Typeface.BOLD), 0, text.length(), Spanned.SPAN_INCLUSIVE_INCLUSIVE);
    else if (!weight.equals("regular") && family == null) family = "sans-serif-medium";
    if (family != null) spanned.setSpan(new TypefaceSpan(family), 0, text.length(), Spanned.SPAN_INCLUSIVE_INCLUSIVE);
    return spanned;
  }

  private static int horizontal(String alignment, int fallback) {
    return alignment.equals("center") ? Gravity.CENTER_HORIZONTAL
        : alignment.equals("trailing") ? Gravity.END
        : alignment.equals("leading") ? Gravity.START : fallback;
  }

  private static int frame(String alignment) {
    return horizontal(alignment, Gravity.CENTER_HORIZONTAL) | Gravity.CENTER_VERTICAL;
  }

  private static RemoteViews view(Context context, String name) {
    return new RemoteViews(context.getPackageName(), layout(context, name));
  }

  private static int layout(Context context, String name) {
    return context.getResources().getIdentifier(name, "layout", context.getPackageName());
  }

  private static int id(Context context, String name) {
    return context.getResources().getIdentifier(name, "id", context.getPackageName());
  }

  private static int px(Context context, float dp) {
    return Math.round(dp * context.getResources().getDisplayMetrics().density);
  }
}
