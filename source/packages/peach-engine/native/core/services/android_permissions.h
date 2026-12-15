#ifndef PEACH_SERVICE_ANDROID_PERMISSIONS_H_
#define PEACH_SERVICE_ANDROID_PERMISSIONS_H_
#include <algorithm>
#include <string>
#include <vector>

// the Android runtime permissions behind each permission kind, read by the
// permission services and by the shell's grant dialog.
namespace peach::services {
struct AndroidPermission {
  const char* kind;
  const char* preferred;
  std::vector<std::string> aliases, canonical;
};
inline const AndroidPermission androidPermissions[] = {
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
inline const AndroidPermission* androidEntry(const std::string& kind) {
  for (const auto& row : androidPermissions)
    if (kind == row.kind || std::find(row.canonical.begin(), row.canonical.end(), kind) != row.canonical.end()) return &row;
  return nullptr;
}
// the manifest permissions one runtime request for a kind asks for, the preferred one first
inline std::vector<std::string> androidPermissionNames(const std::string& kind) {
  const auto entry = androidEntry(kind);
  if (!entry) return {};
  std::vector<std::string> names{entry->preferred};
  names.insert(names.end(), entry->aliases.begin(), entry->aliases.end());
  return names;
}
}
#endif
