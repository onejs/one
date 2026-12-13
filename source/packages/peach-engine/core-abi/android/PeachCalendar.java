package dev.peach.core;

import android.Manifest;
import android.app.Activity;
import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.provider.CalendarContract;
import android.provider.CalendarContract.Calendars;
import android.provider.CalendarContract.Events;
import android.provider.CalendarContract.Instances;
import java.text.ParseException;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Calendar;
import java.util.List;
import java.util.Locale;
import java.util.TimeZone;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

// One.Calendar events on CalendarContract. an event's identifier is its event id;
// editing or deleting one occurrence of a series writes an exception event, which
// Android gives its own id. all-day events cross as local midnights, the way
// EventKit reports them, and are stored at UTC midnights as Android requires.
// calls run one at a time, in order, as on iOS.
final class PeachCalendar {
  private static final int PERMISSION = 0x6108;
  private static final String REQUESTED = "one.calendar.requested";
  private static final String[] PERMISSIONS = {
    Manifest.permission.READ_CALENDAR, Manifest.permission.WRITE_CALENDAR
  };
  private static final long DAY = 86_400_000L;
  private static final double MAX_TIME = 8_640_000_000_000_000.0;
  private static final String[] INSTANCE = {
    Instances.EVENT_ID, Instances.TITLE, Instances.BEGIN, Instances.END, Instances.ALL_DAY,
    Instances.EVENT_LOCATION, Instances.RRULE, Instances.DTSTART
  };

  private final Activity activity;
  private final ContentResolver resolver;
  private final SharedPreferences preferences;
  private final ExecutorService serial = Executors.newSingleThreadExecutor();
  private final List<BiConsumer<String, String>> permissionReplies = new ArrayList<>();

  PeachCalendar(Activity activity) {
    this.activity = activity;
    this.resolver = activity.getContentResolver();
    this.preferences = activity.getPreferences(Activity.MODE_PRIVATE);
  }

  String sync(String method, String options) {
    try {
      if (!"getPermissionStatus".equals(method))
        return new JSONObject().put("error", "E_NATIVE_SOURCE: Unknown Calendar method " + method).toString();
      return new JSONObject().put("value", status()).toString();
    } catch (JSONException failure) {
      return "{\"error\":\"E_CALENDAR_FETCH: Calendar: invalid native reply\"}";
    }
  }

  void call(String method, JSONObject options, boolean resumed, BiConsumer<String, String> reply) {
    String verb = "remove".equals(method) ? "delete" : method;
    if (!declared()) {
      reply.accept(null, "E_CALENDAR_MANIFEST: Calendar." + verb + ": set native.app.calendar.usage");
      return;
    }
    if ("requestPermission".equals(method)) {
      if (!"notDetermined".equals(status())) {
        reply.accept(JSONObject.quote(status()), null);
      } else if (!permissionReplies.isEmpty()) {
        permissionReplies.add(reply);
      } else if (!resumed) {
        reply.accept(null, "E_CALENDAR_PERMISSION: Calendar.requestPermission: app must be active");
      } else {
        permissionReplies.add(reply);
        activity.requestPermissions(PERMISSIONS, PERMISSION);
      }
      return;
    }
    serial.execute(() -> {
      try {
        if (!"fullAccess".equals(status()))
          throw new Failure("CALENDAR_PERMISSION", verb, "full calendar access is required");
        reply.accept(run(method, verb, options), null);
      } catch (Failure failure) {
        reply.accept(null, failure.getMessage());
      } catch (Exception failure) {
        String code = "list".equals(method) ? "CALENDAR_FETCH"
            : "remove".equals(method) ? "CALENDAR_DELETE" : "CALENDAR_SAVE";
        reply.accept(null, "E_" + code + ": Calendar." + verb + ": " + failure.getMessage());
      }
    });
  }

  boolean onPermission(int code) {
    if (code != PERMISSION) return false;
    preferences.edit().putBoolean(REQUESTED, true).apply();
    List<BiConsumer<String, String>> pending = new ArrayList<>(permissionReplies);
    permissionReplies.clear();
    for (BiConsumer<String, String> reply : pending) reply.accept(JSONObject.quote(status()), null);
    return true;
  }

  void close() {
    serial.shutdown();
  }

  private static final class Failure extends Exception {
    Failure(String code, String verb, String message) {
      super("E_" + code + ": Calendar." + verb + ": " + message);
    }
  }

  private String run(String method, String verb, JSONObject options) throws Exception {
    switch (method) {
      case "list": {
        double start = options.getDouble("startMs"), end = options.getDouble("endMs");
        double limit = options.getDouble("limit");
        if (!Double.isFinite(start) || !Double.isFinite(end) || end <= start
            || end - start > 366 * DAY || !whole(limit, 500))
          throw new Failure("CALENDAR_INPUT", verb, "use a range up to 366 days and a limit from 1 to 500");
        JSONArray events = new JSONArray();
        try (Cursor cursor = instances((long) start, (long) end, null, null)) {
          while (cursor != null && cursor.moveToNext() && events.length() < limit)
            events.put(info(cursor));
        }
        return events.toString();
      }
      case "create": {
        JSONObject input = options.getJSONObject("input");
        String title = input.getString("title").trim();
        double start = input.getDouble("startMs"), end = input.getDouble("endMs");
        if (title.isEmpty() || !Double.isFinite(start) || !Double.isFinite(end) || end <= start)
          throw new Failure("CALENDAR_INPUT", verb, "title and increasing finite times are required");
        JSONObject recurrence = input.optJSONObject("recurrence");
        String rule = recurrence == null ? null : rule(recurrence, start);
        if (recurrence != null && rule == null)
          throw new Failure("CALENDAR_INPUT", verb, "recurrence needs a whole-number interval and one valid end");
        long calendar = writableCalendar();
        if (calendar < 0) throw new Failure("CALENDAR_UNAVAILABLE", verb, "no writable calendar is available");
        boolean allDay = input.optBoolean("allDay");
        ContentValues values = new ContentValues();
        values.put(Events.CALENDAR_ID, calendar);
        values.put(Events.TITLE, title);
        times(values, (long) start, (long) end, allDay, rule);
        Uri created = resolver.insert(Events.CONTENT_URI, values);
        if (created == null) throw new Failure("CALENDAR_SAVE", verb, "saved event has no identifier");
        return JSONObject.quote(String.valueOf(ContentUris.parseId(created)));
      }
      case "update": {
        String identifier = options.getString("identifier").trim();
        double original = options.getDouble("originalStartMs");
        JSONObject changes = options.getJSONObject("changes");
        if (identifier.isEmpty() || !finiteTime(original) || changes.length() == 0)
          throw new Failure("CALENDAR_INPUT", verb, "an event and at least one change are required");
        JSONObject event = occurrence(identifier, (long) original);
        if (event == null) throw new Failure("CALENDAR_NOT_FOUND", verb, "event occurrence was not found");
        double start = changes.optDouble("startMs", event.getDouble("startMs"));
        double end = changes.optDouble("endMs", event.getDouble("endMs"));
        if (!finiteTime(start) || !finiteTime(end) || end <= start)
          throw new Failure("CALENDAR_INPUT", verb, "increasing finite times are required");
        ContentValues values = new ContentValues();
        if (changes.has("title")) {
          String title = changes.getString("title").trim();
          if (title.isEmpty()) throw new Failure("CALENDAR_INPUT", verb, "title cannot be empty");
          values.put(Events.TITLE, title);
        }
        if (changes.has("location")) values.put(Events.EVENT_LOCATION, changes.getString("location"));
        boolean allDay = changes.optBoolean("allDay", event.getBoolean("allDay"));
        times(values, (long) start, (long) end, allDay, null);
        long id = Long.parseLong(identifier);
        if (event.has("recurrence")) {
          // an exception inherits the series' duration, which the provider will not trade for an end
          long length = values.getAsLong(Events.DTEND) - values.getAsLong(Events.DTSTART);
          values.remove(Events.DTEND);
          values.put(Events.DURATION, allDay ? "P" + length / DAY + "D" : "P" + length / 1000 + "S");
          values.put(Events.ORIGINAL_INSTANCE_TIME, event.getLong("instance"));
          Uri exception = resolver.insert(
              ContentUris.withAppendedId(Events.CONTENT_EXCEPTION_URI, id), values);
          if (exception == null) throw new Failure("CALENDAR_SAVE", verb, "saved event has no identifier");
          id = ContentUris.parseId(exception);
        } else if (resolver.update(ContentUris.withAppendedId(Events.CONTENT_URI, id), values, null, null) == 0) {
          throw new Failure("CALENDAR_NOT_FOUND", verb, "event occurrence was not found");
        }
        JSONObject updated = occurrence(String.valueOf(id), (long) start);
        if (updated == null) throw new Failure("CALENDAR_SAVE", verb, "saved event has no identifier");
        updated.remove("instance");
        return updated.toString();
      }
      case "remove": {
        String identifier = options.getString("identifier").trim();
        double start = options.getDouble("startMs");
        if (identifier.isEmpty() || !finiteTime(start))
          throw new Failure("CALENDAR_INPUT", verb, "identifier and finite start time are required");
        JSONObject event = occurrence(identifier, (long) start);
        if (event == null) throw new Failure("CALENDAR_NOT_FOUND", verb, "event occurrence was not found");
        long id = Long.parseLong(identifier);
        if (event.has("recurrence")) {
          ContentValues values = new ContentValues();
          values.put(Events.ORIGINAL_INSTANCE_TIME, event.getLong("instance"));
          values.put(Events.STATUS, Events.STATUS_CANCELED);
          if (resolver.insert(ContentUris.withAppendedId(Events.CONTENT_EXCEPTION_URI, id), values) == null)
            throw new Failure("CALENDAR_DELETE", verb, "could not remove the occurrence");
        } else {
          resolver.delete(ContentUris.withAppendedId(Events.CONTENT_URI, id), null, null);
        }
        return "null";
      }
      default:
        throw new Failure("CALENDAR_INPUT", verb, "unknown method");
    }
  }

  private Cursor instances(long start, long end, String selection, String[] arguments) {
    Uri.Builder range = Instances.CONTENT_URI.buildUpon();
    ContentUris.appendId(range, start);
    ContentUris.appendId(range, end);
    String visible = Instances.VISIBLE + "=1 AND ifnull(" + Instances.STATUS + ",0)!=" + Events.STATUS_CANCELED;
    return resolver.query(range.build(), INSTANCE,
        selection == null ? visible : visible + " AND " + selection, arguments, Instances.BEGIN);
  }

  // the occurrence of the event starting within a second of start, with the
  // instance time Android keys its exceptions by
  private JSONObject occurrence(String identifier, long start) throws JSONException {
    long id;
    try {
      id = Long.parseLong(identifier);
    } catch (NumberFormatException invalid) {
      return null;
    }
    try (Cursor cursor = instances(start - DAY - 1_000, start + DAY + 1_000,
        Instances.EVENT_ID + "=?", new String[] {String.valueOf(id)})) {
      while (cursor != null && cursor.moveToNext()) {
        JSONObject event = info(cursor);
        if (Math.abs(event.getLong("startMs") - start) < 1_000)
          return event.put("instance", cursor.getLong(2));
      }
    }
    return null;
  }

  private JSONObject info(Cursor cursor) throws JSONException {
    boolean allDay = cursor.getInt(4) != 0;
    long begin = cursor.getLong(2), end = cursor.getLong(3);
    JSONObject event = new JSONObject()
        .put("identifier", String.valueOf(cursor.getLong(0)))
        .put("title", cursor.isNull(1) ? "" : cursor.getString(1))
        .put("startMs", allDay ? localMidnight(begin) : begin)
        .put("endMs", allDay ? localMidnight(end) : end)
        .put("allDay", allDay)
        .put("location", cursor.isNull(5) ? "" : cursor.getString(5));
    JSONObject recurrence = cursor.isNull(6) ? null : recurrence(cursor.getString(6));
    if (recurrence != null) event.put("recurrence", recurrence);
    return event;
  }

  private static void times(ContentValues values, long start, long end, boolean allDay, String rule) {
    long dtStart = allDay ? utcMidnight(start) : start;
    long dtEnd = allDay ? Math.max(utcMidnight(end), dtStart + DAY) : end;
    values.put(Events.DTSTART, dtStart);
    values.put(Events.ALL_DAY, allDay ? 1 : 0);
    values.put(Events.EVENT_TIMEZONE, allDay ? "UTC" : TimeZone.getDefault().getID());
    if (rule != null) {
      // a series carries its length as a duration instead of an end
      values.put(Events.RRULE, rule);
      values.put(Events.DURATION, allDay ? "P" + (dtEnd - dtStart) / DAY + "D" : "P" + (dtEnd - dtStart) / 1000 + "S");
      values.putNull(Events.DTEND);
    } else {
      values.put(Events.DTEND, dtEnd);
    }
  }

  private static long utcMidnight(long local) {
    Calendar day = Calendar.getInstance();
    day.setTimeInMillis(local);
    Calendar utc = Calendar.getInstance(TimeZone.getTimeZone("UTC"));
    utc.clear();
    utc.set(day.get(Calendar.YEAR), day.get(Calendar.MONTH), day.get(Calendar.DAY_OF_MONTH));
    return utc.getTimeInMillis();
  }

  private static long localMidnight(long utcMidnight) {
    Calendar utc = Calendar.getInstance(TimeZone.getTimeZone("UTC"));
    utc.setTimeInMillis(utcMidnight);
    Calendar day = Calendar.getInstance();
    day.clear();
    day.set(utc.get(Calendar.YEAR), utc.get(Calendar.MONTH), utc.get(Calendar.DAY_OF_MONTH));
    return day.getTimeInMillis();
  }

  private static String rule(JSONObject recurrence, double start) throws JSONException {
    String frequency = recurrence.getString("frequency");
    double interval = recurrence.optDouble("interval", 1);
    boolean hasEnd = recurrence.has("endDateMs"), hasCount = recurrence.has("occurrenceCount");
    if (!Arrays.asList("daily", "weekly", "monthly", "yearly").contains(frequency)
        || !whole(interval, 1_000) || (hasEnd && hasCount))
      return null;
    StringBuilder rule = new StringBuilder("FREQ=").append(frequency.toUpperCase(Locale.ROOT))
        .append(";INTERVAL=").append((long) interval);
    if (hasEnd) {
      double end = recurrence.getDouble("endDateMs");
      if (!Double.isFinite(end) || end < start || end > MAX_TIME) return null;
      rule.append(";UNTIL=").append(utcStamp().format((long) end));
    } else if (hasCount) {
      double count = recurrence.getDouble("occurrenceCount");
      if (!whole(count, 10_000)) return null;
      rule.append(";COUNT=").append((long) count);
    }
    return rule.toString();
  }

  private static JSONObject recurrence(String rule) throws JSONException {
    JSONObject recurrence = new JSONObject().put("interval", 1);
    for (String part : rule.split(";")) {
      String[] pair = part.split("=", 2);
      if (pair.length != 2) continue;
      switch (pair[0]) {
        case "FREQ": {
          String frequency = pair[1].toLowerCase(Locale.ROOT);
          if (!Arrays.asList("daily", "weekly", "monthly", "yearly").contains(frequency)) return null;
          recurrence.put("frequency", frequency);
          break;
        }
        case "INTERVAL": recurrence.put("interval", Integer.parseInt(pair[1])); break;
        case "COUNT": recurrence.put("occurrenceCount", Integer.parseInt(pair[1])); break;
        case "UNTIL":
          try {
            SimpleDateFormat format = pair[1].length() == 8
                ? new SimpleDateFormat("yyyyMMdd", Locale.ROOT) : utcStamp();
            format.setTimeZone(TimeZone.getTimeZone("UTC"));
            recurrence.put("endDateMs", format.parse(pair[1].replace("Z", "")).getTime());
          } catch (ParseException ignored) {
            // an unreadable end leaves the series ongoing in what One reports
          }
          break;
        default: break;
      }
    }
    return recurrence.has("frequency") ? recurrence : null;
  }

  private static SimpleDateFormat utcStamp() {
    SimpleDateFormat format = new SimpleDateFormat("yyyyMMdd'T'HHmmss", Locale.ROOT);
    format.setTimeZone(TimeZone.getTimeZone("UTC"));
    return format;
  }

  private long writableCalendar() {
    try (Cursor cursor = resolver.query(Calendars.CONTENT_URI,
        new String[] {Calendars._ID},
        Calendars.VISIBLE + "=1 AND " + Calendars.CALENDAR_ACCESS_LEVEL + ">=" + Calendars.CAL_ACCESS_CONTRIBUTOR,
        null, Calendars.IS_PRIMARY + " DESC, " + Calendars._ID)) {
      return cursor != null && cursor.moveToFirst() ? cursor.getLong(0) : -1;
    }
  }

  private static boolean whole(double value, double maximum) {
    return value >= 1 && value <= maximum && Math.rint(value) == value;
  }

  private static boolean finiteTime(double value) {
    return Double.isFinite(value) && Math.abs(value) <= MAX_TIME;
  }

  private String status() {
    boolean read = granted(Manifest.permission.READ_CALENDAR);
    boolean write = granted(Manifest.permission.WRITE_CALENDAR);
    if (read && write) return "fullAccess";
    if (write) return "writeOnly";
    return !preferences.getBoolean(REQUESTED, false)
        || activity.shouldShowRequestPermissionRationale(Manifest.permission.READ_CALENDAR)
        ? "notDetermined" : "denied";
  }

  private boolean granted(String permission) {
    return activity.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED;
  }

  private boolean declared() {
    try {
      String[] requested = activity.getPackageManager()
          .getPackageInfo(activity.getPackageName(), PackageManager.GET_PERMISSIONS).requestedPermissions;
      return requested != null && Arrays.asList(requested).containsAll(Arrays.asList(PERMISSIONS));
    } catch (PackageManager.NameNotFoundException failure) {
      return false;
    }
  }
}
