// Native direct-dispatch answers for permissions_wasm.cpp (12) and
// audio_wasm.cpp (1).
// Group 1 (real native C++ behavior): services_compare, services_same_json,
// services_convert, services_storage_error.
// Group 2 (browser service promise/host/audio bridge): 9 no-host answers.
#ifdef PEACH_HOST_DIRECT_DISPATCH

#include "../value_codec.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

namespace {

inline void* argPtr(const double* args, int count, int index) {
  if (!args || index < 0 || index >= count) return nullptr;
  return reinterpret_cast<void*>(static_cast<uintptr_t>(args[index]));
}

inline int argI32(const double* args, int count, int index) {
  return (args && index >= 0 && index < count) ? static_cast<int>(args[index]) : 0;
}

inline size_t argSize(const double* args, int count, int index) {
  return (args && index >= 0 && index < count && args[index] > 0)
             ? static_cast<size_t>(args[index])
             : 0;
}

inline double retPtr(const void* p) {
  return static_cast<double>(reinterpret_cast<uintptr_t>(p));
}

inline double framed(const peach::value::Value& value) {
  thread_local peach::value::Writer writer;
  return retPtr(writer.frame(value));
}

int compareStrings(std::string_view a, std::string_view b) {
  const size_t n = std::min(a.size(), b.size());
  for (size_t i = 0; i < n; ++i) {
    unsigned char ca = static_cast<unsigned char>(a[i]);
    unsigned char cb = static_cast<unsigned char>(b[i]);
    unsigned char la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca - 'A' + 'a') : ca;
    unsigned char lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb - 'A' + 'a') : cb;
    if (la != lb) return la < lb ? -1 : 1;
  }
  if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
  const int raw = std::memcmp(a.data(), b.data(), n);
  return raw < 0 ? -1 : (raw > 0 ? 1 : 0);
}

void appendJsonString(std::string& out, const std::string& text) {
  out.push_back('"');
  for (unsigned char c : text) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
    }
  }
  out.push_back('"');
}

bool serializeJson(const peach::services::Value& v, std::string& out) {
  switch (v.kind) {
    case PEACH_SERVICE_UNDEFINED:
    case PEACH_SERVICE_RESOURCE:
      return false;
    case PEACH_SERVICE_NULL:
      out += "null";
      return true;
    case PEACH_SERVICE_BOOLEAN:
      out += v.truthy() ? "true" : "false";
      return true;
    case PEACH_SERVICE_NUMBER:
      if (!std::isfinite(v.number)) {
        out += "null";
      } else {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.17g", v.number == 0.0 ? 0.0 : v.number);
        out += buf;
      }
      return true;
    case PEACH_SERVICE_TEXT:
      appendJsonString(out, v.text);
      return true;
    case PEACH_SERVICE_ARRAY:
      out.push_back('[');
      for (size_t i = 0; i < v.items.size(); ++i) {
        if (i) out.push_back(',');
        if (!serializeJson(v.items[i], out)) out += "null";
      }
      out.push_back(']');
      return true;
    case PEACH_SERVICE_OBJECT: {
      out.push_back('{');
      bool first = true;
      for (size_t i = 0; i < v.keys.size() && i < v.items.size(); ++i) {
        if (v.items[i].kind == PEACH_SERVICE_UNDEFINED || v.items[i].kind == PEACH_SERVICE_RESOURCE)
          continue;
        if (!first) out.push_back(',');
        first = false;
        appendJsonString(out, v.keys[i]);
        out.push_back(':');
        serializeJson(v.items[i], out);
      }
      out.push_back('}');
      return true;
    }
  }
  return false;
}

double convertToNumber(const peach::services::Value& v) {
  switch (v.kind) {
    case PEACH_SERVICE_NUMBER: return v.number;
    case PEACH_SERVICE_BOOLEAN: return v.truthy() ? 1.0 : 0.0;
    case PEACH_SERVICE_NULL: return 0.0;
    case PEACH_SERVICE_TEXT: {
      if (v.text.empty()) return 0.0;
      char* end = nullptr;
      const double parsed = std::strtod(v.text.c_str(), &end);
      if (end == v.text.c_str()) return NAN;
      while (end && (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\r')) ++end;
      return (end && *end == '\0') ? parsed : NAN;
    }
    default: return NAN;
  }
}

std::string convertToString(const peach::services::Value& v) {
  switch (v.kind) {
    case PEACH_SERVICE_UNDEFINED: return "undefined";
    case PEACH_SERVICE_NULL: return "null";
    case PEACH_SERVICE_BOOLEAN: return v.truthy() ? "true" : "false";
    case PEACH_SERVICE_NUMBER: {
      if (std::isnan(v.number)) return "NaN";
      if (std::isinf(v.number)) return v.number < 0 ? "-Infinity" : "Infinity";
      char buf[64];
      std::snprintf(buf, sizeof(buf), "%.17g", v.number == 0.0 ? 0.0 : v.number);
      return buf;
    }
    case PEACH_SERVICE_TEXT: return v.text;
    default: return "[object Object]";
  }
}

}  // namespace

extern "C" {

// --- Group 1: Real native C++ behavior ---

double peach_host_import__services_compare(const double* args, int count) {
  const auto* left = static_cast<const char*>(argPtr(args, count, 0));
  const size_t leftLen = argSize(args, count, 1);
  const auto* right = static_cast<const char*>(argPtr(args, count, 2));
  const size_t rightLen = argSize(args, count, 3);
  return static_cast<double>(
      compareStrings(std::string_view(left ? left : "", leftLen),
                     std::string_view(right ? right : "", rightLen)));
}

double peach_host_import__services_same_json(const double* args, int count) {
  const auto left = peach::value::decode(static_cast<const uint8_t*>(argPtr(args, count, 0)));
  const auto right = peach::value::decode(static_cast<const uint8_t*>(argPtr(args, count, 1)));
  std::string a, b;
  const bool hasA = serializeJson(left, a);
  const bool hasB = serializeJson(right, b);
  return (hasA == hasB && (!hasA || a == b)) ? 1.0 : 0.0;
}

double peach_host_import__services_convert(const double* args, int count) {
  const bool toNumber = argI32(args, count, 0) != 0;
  const auto value = peach::value::decode(static_cast<const uint8_t*>(argPtr(args, count, 1)));
  if (toNumber) return framed(peach::value::Value(convertToNumber(value)));
  return framed(peach::value::Value(convertToString(value)));
}

double peach_host_import__services_storage_error(const double* args, int count) {
  const auto err = peach::value::decode(static_cast<const uint8_t*>(argPtr(args, count, 0)));
  std::fprintf(stderr, "[peach-services] storage sync listener failed: %s\n",
               err.kind == PEACH_SERVICE_TEXT ? err.text.c_str() : "(error)");
  return 0.0;
}

// --- Group 2: Browser JS promise / service host / HTML audio bridge ---

double peach_host_import__services_schedule(const double*, int) { return 0.0; }
double peach_host_import__services_arm(const double*, int) { return 0.0; }
double peach_host_import__services_cancel(const double*, int) { return 0.0; }
double peach_host_import__services_settle(const double*, int) { return 0.0; }
double peach_host_import__services_notify(const double*, int) { return 0.0; }
double peach_host_import__services_primitive(const double*, int) { return 0.0; }
double peach_host_import__services_request(const double*, int) { return 0.0; }
double peach_host_import__services_read(const double*, int) { return 0.0; }
double peach_host_import__peach_audio_host_request(const double*, int) { return 0.0; }

}  // extern "C"

#endif
