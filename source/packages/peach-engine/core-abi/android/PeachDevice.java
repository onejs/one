package dev.peach.core;

import android.app.Activity;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.res.Configuration;
import android.database.ContentObserver;
import android.icu.util.Calendar;
import android.icu.util.LocaleData;
import android.icu.util.ULocale;
import android.os.Build;
import android.os.Handler;
import android.os.LocaleList;
import android.provider.Settings;
import android.text.TextUtils;
import android.text.format.DateFormat;
import android.view.View;
import androidx.core.content.ContextCompat;
import java.text.DecimalFormatSymbols;
import java.util.Currency;
import java.util.Locale;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachDevice {
  private final Activity activity;
  private final BiConsumer<String, String> emit;
  private boolean listening;

  PeachDevice(Activity activity, BiConsumer<String, String> emit) {
    this.activity = activity;
    this.emit = emit;
  }

  private static String idiom(Configuration config) {
    switch (config.uiMode & Configuration.UI_MODE_TYPE_MASK) {
      case Configuration.UI_MODE_TYPE_TELEVISION: return "tv";
      case Configuration.UI_MODE_TYPE_WATCH: return "watch";
      case Configuration.UI_MODE_TYPE_CAR: return "car";
      default: return config.smallestScreenWidthDp >= 600 ? "pad" : "phone";
    }
  }

  static String platformConstants(Configuration config) throws JSONException {
    String type = idiom(config);
    return new JSONObject().put("Version", Build.VERSION.SDK_INT)
        .put("interfaceIdiom", type.equals("watch") || type.equals("car") ? "unknown" : type)
        .put("systemName", "Android").put("osVersion", Build.VERSION.RELEASE)
        .put("isRTL", config.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL)
        .put("forceTouchAvailable", false).put("isMacCatalyst", false).put("isTesting", false)
        .toString();
  }

  private JSONObject info() throws JSONException {
    Configuration config = activity.getResources().getConfiguration();
    return new JSONObject().put("model", Build.MODEL).put("systemName", "Android")
        .put("systemVersion", Build.VERSION.RELEASE).put("interfaceIdiom", idiom(config))
        .put("isSimulator", Build.HARDWARE.equals("ranchu") || Build.HARDWARE.equals("goldfish")
            || Build.PRODUCT.startsWith("sdk_gphone") || Build.FINGERPRINT.startsWith("generic"))
        .put("vendorIdentifier", Settings.Secure.getString(activity.getContentResolver(), Settings.Secure.ANDROID_ID));
  }

  private static Currency currency(Locale locale) {
    if (locale.getCountry().isEmpty()) return null;
    try { return Currency.getInstance(locale); }
    catch (IllegalArgumentException unknownRegion) { return null; }
  }

  private LocaleList locales() {
    return activity.getResources().getConfiguration().getLocales();
  }

  private JSONObject localizationInfo() throws JSONException {
    LocaleList locales = locales();
    Locale first = locales.get(0);
    Calendar calendar = Calendar.getInstance(first);
    Currency money = currency(first);
    JSONArray languages = new JSONArray();
    for (int i = 0; i < locales.size(); i++) languages.put(locales.get(i).toLanguageTag());
    return new JSONObject().put("localeIdentifier", first.toLanguageTag()).put("preferredLanguages", languages)
        .put("calendarIdentifier", calendar.getType()).put("timeZoneIdentifier", calendar.getTimeZone().getID())
        .put("timeZoneOffsetSeconds", calendar.getTimeZone().getOffset(System.currentTimeMillis()) / 1000)
        .put("currencyCode", money == null ? null : money.getCurrencyCode());
  }

  String localization(boolean calendars) throws JSONException {
    LocaleList locales = locales();
    Locale first = locales.get(0);
    JSONArray entries = new JSONArray();
    if (calendars) {
      Calendar calendar = Calendar.getInstance(first);
      String type = calendar.getType();
      return entries.put(new JSONObject()
          .put("calendar", type.equals("gregorian") ? "gregory" : type)
          .put("timeZone", calendar.getTimeZone().getID())
          .put("uses24hourClock", DateFormat.is24HourFormat(activity))
          .put("firstWeekday", calendar.getFirstDayOfWeek())).toString();
    }
    DecimalFormatSymbols symbols = DecimalFormatSymbols.getInstance(first);
    Currency money = currency(first);
    String region = first.getCountry();
    LocaleData.MeasurementSystem units = LocaleData.getMeasurementSystem(ULocale.forLocale(first));
    String measurement = units == LocaleData.MeasurementSystem.US ? "us"
        : units == LocaleData.MeasurementSystem.UK ? "uk" : "metric";
    for (int i = 0; i < locales.size(); i++) {
      Locale locale = locales.get(i);
      Currency local = currency(locale);
      entries.put(new JSONObject().put("languageTag", locale.toLanguageTag())
          .put("languageCode", locale.getLanguage().isEmpty() ? null : locale.getLanguage())
          .put("languageScriptCode", locale.getScript().isEmpty() ? null : locale.getScript())
          .put("regionCode", region.isEmpty() ? null : region)
          .put("languageRegionCode", locale.getCountry().isEmpty() ? null : locale.getCountry())
          .put("currencyCode", money == null ? null : money.getCurrencyCode())
          .put("currencySymbol", money == null ? null : money.getSymbol(first))
          .put("languageCurrencyCode", local == null ? null : local.getCurrencyCode())
          .put("languageCurrencySymbol", local == null ? null : local.getSymbol(locale))
          .put("decimalSeparator", String.valueOf(symbols.getDecimalSeparator()))
          .put("digitGroupingSeparator", String.valueOf(symbols.getGroupingSeparator()))
          .put("textDirection", TextUtils.getLayoutDirectionFromLocale(locale) == View.LAYOUT_DIRECTION_RTL ? "rtl" : "ltr")
          .put("measurementSystem", measurement)
          .put("temperatureUnit", "us".equals(measurement) ? "fahrenheit" : "celsius"));
    }
    return entries.toString();
  }

  private final BroadcastReceiver changed = new BroadcastReceiver() {
    @Override public void onReceive(Context context, Intent intent) { emit.accept("@one/Device", "true"); }
  };
  private final ContentObserver timeFormat = new ContentObserver(new Handler(android.os.Looper.getMainLooper())) {
    @Override public void onChange(boolean self) { emit.accept("@one/Device", "true"); }
  };

  void call(String method, BiConsumer<String, String> reply) throws JSONException {
    switch (method) {
      case "getInfo": reply.accept(info().toString(), null); return;
      case "getLocalizationInfo": reply.accept(localizationInfo().toString(), null); return;
      case "listen":
        if (!listening) {
          IntentFilter filter = new IntentFilter(Intent.ACTION_LOCALE_CHANGED);
          filter.addAction(Intent.ACTION_TIMEZONE_CHANGED);
          ContextCompat.registerReceiver(activity, changed, filter, ContextCompat.RECEIVER_NOT_EXPORTED);
          activity.getContentResolver().registerContentObserver(
              Settings.System.getUriFor(Settings.System.TIME_12_24), false, timeFormat);
          listening = true;
        }
        break;
      case "unlisten": close(); break;
      default: throw new IllegalArgumentException(method);
    }
    reply.accept("null", null);
  }

  void close() {
    if (!listening) return;
    activity.unregisterReceiver(changed);
    activity.getContentResolver().unregisterContentObserver(timeFormat);
    listening = false;
  }
}
