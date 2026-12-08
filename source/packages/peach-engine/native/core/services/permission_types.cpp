#include "permission_types.h"

namespace peach::services {
namespace {
Value list(std::initializer_list<Value> values) { auto result = Value::array(); result.items = values; return result; }
struct Catalog {
  const char* kind;
  const char* display;
  double version;
  bool limited;
  double limitedVersion;
  const char* prompt;
};
const Catalog catalog[] = {
  {"app-tracking-transparency", "Tracking", 14, false, 0, "tracking"},
  {"bluetooth", "Bluetooth", 13, false, 0, "binary"},
  {"calendars", "Calendars", 6, true, 17, "calendar"},
  {"camera", "Camera", 7, false, 0, "binary"},
  {"contacts", "Contacts", 6, true, 18, "contacts"},
  {"face-id", "Face ID", 11, false, 0, "binary"},
  {"local-network", "Local Network", 14, false, 0, "binary"},
  {"location-always", "Location", 2, false, 0, "location"},
  {"location-when-in-use", "Location", 8, false, 0, "location"},
  {"media-library", "Media & Apple Music", 9.3, false, 0, "binary"},
  {"microphone", "Microphone", 7, false, 0, "binary"},
  {"motion", "Motion & Fitness", 7, false, 0, "binary"},
  {"notifications", "Notifications", 10, false, 0, "binary"},
  {"photo-library", "Photos", 6, true, 14, "photos"},
  {"photo-library-add-only", "Add Photos Only", 14, false, 0, "binary"},
  {"reminders", "Reminders", 6, false, 0, "binary"},
  {"siri", "Siri", 10, false, 0, "binary"},
  {"speech-recognition", "Speech Recognition", 10, false, 0, "binary"},
};
struct Android {
  const char* kind;
  const char* preferred;
  std::vector<std::string> aliases, canonical;
};
const Android android[] = {
  {"bluetooth", "android.permission.BLUETOOTH_CONNECT", {"android.permission.BLUETOOTH_ADVERTISE", "android.permission.BLUETOOTH_SCAN"}, {}},
  {"calendars", "android.permission.READ_CALENDAR", {"android.permission.WRITE_CALENDAR"}, {"reminders"}},
  {"camera", "android.permission.CAMERA", {}, {}},
  {"contacts", "android.permission.READ_CONTACTS", {"android.permission.WRITE_CONTACTS", "android.permission.GET_ACCOUNTS"}, {}},
  {"local-network", "android.permission.NEARBY_WIFI_DEVICES", {}, {}},
  {"location-always", "android.permission.ACCESS_BACKGROUND_LOCATION", {}, {}},
  {"location-when-in-use", "android.permission.ACCESS_FINE_LOCATION", {"android.permission.ACCESS_COARSE_LOCATION"}, {}},
  {"media-library", "android.permission.READ_MEDIA_AUDIO", {}, {}},
  {"microphone", "android.permission.RECORD_AUDIO", {}, {"speech-recognition"}},
  {"motion", "android.permission.ACTIVITY_RECOGNITION", {"android.permission.BODY_SENSORS", "android.permission.BODY_SENSORS_BACKGROUND"}, {}},
  {"notifications", "android.permission.POST_NOTIFICATIONS", {}, {}},
  {"photo-library", "android.permission.READ_MEDIA_IMAGES", {"android.permission.READ_MEDIA_VIDEO", "android.permission.READ_MEDIA_VISUAL_USER_SELECTED", "android.permission.READ_EXTERNAL_STORAGE"}, {}},
  {"photo-library-add-only", "android.permission.WRITE_EXTERNAL_STORAGE", {}, {}},
};
const Android* androidEntry(const std::string& kind) {
  for (const auto& row : android)
    if (kind == row.kind || std::find(row.canonical.begin(), row.canonical.end(), kind) != row.canonical.end()) return &row;
  return nullptr;
}
}
const Value& permissionCatalog() {
  static const auto value = [] {
    auto entries = Value::array();
    for (const auto& row : catalog) {
      auto entry = record({{"kind", row.kind}, {"displayName", row.display}, {"minimumIOSVersion", row.version}, {"supportsLimited", row.limited}});
      if (row.limitedVersion) entry.set("limitedIntroducedIOSVersion", row.limitedVersion);
      entry.set("promptStyle", row.prompt).set("initialStatus", "not-determined");
      auto statuses = list({"authorized", "denied"});
      if (row.limited) statuses.items.push_back("limited");
      entry.set("settingsEditableStatuses", std::move(statuses));
      entries.items.push_back(std::move(entry));
    }
    return entries;
  }();
  return value;
}
const Value* permissionCatalogEntry(const std::string& kind) {
  for (const auto& entry : permissionCatalog().items) if (entry.get("kind").text == kind) return &entry;
  return nullptr;
}
const Value& notificationDefaults() {
  static const auto value = record({
    {"authorizationStatus", "not-determined"}, {"alerts", true}, {"sounds", true}, {"badges", true}, {"lockScreen", true}, {"notificationCenter", true}, {"banners", true},
    {"bannerStyle", "temporary"}, {"previews", "always"}, {"grouping", "automatic"}, {"criticalAlerts", false}, {"announcements", false}, {"scheduledDelivery", false}, {"timeSensitive", false},
  });
  return value;
}
Value initialPermission(const std::string& kind) {
  auto state = record({{"kind", kind}, {"status", "not-determined"}, {"canAskAgain", true}, {"requested", false}});
  if (kind == "notifications") {
    auto settings = notificationDefaults();
    for (const char* key : {"alerts", "sounds", "badges", "lockScreen", "notificationCenter", "banners"}) settings.set(key, false);
    state.set("notifications", std::move(settings));
  }
  if (kind == "location-always" || kind == "location-when-in-use") state.set("locationAccuracy", "full");
  return state;
}
Reply mutatedPermission(const std::string& platform, const std::string& kind, const Value& mutation) {
  const auto entry = permissionCatalogEntry(kind);
  if (!entry) return {{}, "[sootsim] unknown system permission: " + kind};
  const auto& status = mutation.get("status").text;
  auto failure = [&](const std::string& detail) -> Reply { return {{}, "[sootsim] " + kind + " does not support " + detail}; };
  if (status == "limited" && (!entry->get("supportsLimited").truthy() ||
      (kind == "calendars" && platform != "ios"))) return failure("limited authorization");
  if ((status == "provisional" || status == "ephemeral") && kind != "notifications") return failure(status + " authorization");
  const bool supportsOnce = kind == "location-when-in-use" ||
      (platform == "android" && (kind == "camera" || kind == "microphone"));
  if (mutation.get("authorizationScope").text == "once" && !supportsOnce) return failure("allow-once authorization");
  if (mutation.get("locationAccuracy").truthy() && kind != "location-always" && kind != "location-when-in-use") return failure("location accuracy");
  auto state = record({{"kind", kind}, {"status", status}, {"requested", status != "not-determined"}, {"canAskAgain", status == "not-determined" || (status == "denied" && mutation.get("canAskAgain").kind == PEACH_SERVICE_BOOLEAN && mutation.get("canAskAgain").truthy())}});
  if (status == "authorized") state.set("authorizationScope", mutation.get("authorizationScope").defined() ? mutation.get("authorizationScope") : Value("persistent"));
  if (kind == "location-always" || kind == "location-when-in-use") state.set("locationAccuracy", status == "authorized" && mutation.get("locationAccuracy").defined() ? mutation.get("locationAccuracy") : Value("full"));
  if (kind == "notifications") {
    const bool enabled = status == "authorized" || status == "provisional" || status == "ephemeral";
    const bool presenting = enabled && status != "provisional";
    auto settings = notificationDefaults();
    settings.set("authorizationStatus", status);
    for (const char* key : {"alerts", "sounds", "badges", "lockScreen", "banners"}) settings.set(key, presenting);
    settings.set("notificationCenter", enabled);
    state.set("notifications", std::move(settings));
  }
  if (status == "limited") state.set("limitedResourceIds", mutation.get("limitedResourceIds").defined() ? mutation.get("limitedResourceIds") : Value::array());
  return {std::move(state), {}};
}
Value stampPermission(Value row, const Value& counter) { row.set("revision", (counter.kind == PEACH_SERVICE_NUMBER ? counter.number : 0) + 1); return row; }
double maximumPermissionRevision(const Value& rows) {
  double result = 0;
  for (const auto& row : rows.items) { const auto& value = row.get("revision"); if (value.kind == PEACH_SERVICE_NUMBER) { if (std::isnan(value.number)) return value.number; result = std::max(result, value.number); } }
  return result;
}
Value permissionRowsForApp(const Value& rows, const std::string& app) { auto result = Value::array(); for (const auto& row : rows.items) if (row.get("appId").text == app) result.items.push_back(row); return result; }
Value androidKinds() { auto result = Value::array(); for (const auto& row : android) result.items.push_back(row.kind); return result; }
Value androidPermissionKind(const std::string& name) {
  for (const auto& row : android) if (name == row.preferred || std::find(row.aliases.begin(), row.aliases.end(), name) != row.aliases.end()) return Value(row.kind);
  return Value::null();
}
Value androidRuntimeKind(const std::string& kind) { const auto entry = androidEntry(kind); return entry ? Value(entry->kind) : Value::null(); }
Reply androidPermissionName(const std::string& kind) { const auto entry = androidEntry(kind); return entry ? Reply{Value(entry->preferred), {}} : Reply{{}, "[sootsim] unknown Android permission kind: " + kind}; }
std::string permissionKey(const std::string& app, const std::string& platform, const std::string& kind) { return app + std::string(1, '\0') + platform + std::string(1, '\0') + kind; }
}
