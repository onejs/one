#include "slot_records.h"
#include "transform_style.h"
#include <unordered_map>
#include "style_entries.h"
#include "style_store.h"
#include "../peach_core_closure.h"
#include "../scene_slots.h"
#include "../../paint/paint_facts.h"
#include "../../scene_table.h"
#include "../../transform_plane.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

extern "C" uintptr_t peach_style_record();
extern "C" int peach_style_family_cache(int slot, unsigned family, int operation);

namespace peach_style_store {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTrigResidue = 1e-12;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// must match native/scene-table.cpp styleRecord layout
constexpr int kRecordStyleFlags = 0;
constexpr int kRecordTranslateX = 5;
constexpr int kRecordTranslateY = 6;
constexpr int kRecordOpCount = 7;
constexpr int kRecordOriginModeX = 8;
constexpr int kRecordOriginX = 9;
constexpr int kRecordOriginModeY = 10;
constexpr int kRecordOriginY = 11;
constexpr int kRecordTransformLength = 12;
// writeStyle asks for the style flags and z to be composed natively
constexpr int kRecordCompose = 14;
constexpr int kRecordOps = 16;

constexpr int kOpRotate = 3;
constexpr int kOriginCenter = 0;
constexpr int kOriginAbsolute = 1;
constexpr int kOriginPercent = 2;
constexpr int kOriginEnd = 3;

enum OriginResolvedKind {
  kAxisCenter = 0,
  kAxisEnd = 1,
  kAxisAbsolute = 2,
  kAxisPercent = 3,
  kAxisNaN = 4,
};

struct OriginAxis {
  OriginResolvedKind kind = kAxisCenter;
  double value = 0.0;
};

struct TransformOp {
  int entryIndex = 0;
  int keyKind = kTKeyUnknown;
  bool isStringAngle = false;
  bool endsWithRad = false;
  bool isPercent = false;
  bool hasNumericVal = false;
  bool hasFiniteNum = false;
  bool rawNonTranslate = false;
  bool rawNullish = false;
  double num = 0.0;
  double fallbackNum = 0.0;
  bool hasFallbackNum = false;
  double matrixVals[16]{};
  int matrixLen = 0;
  bool matrixValid = false;
  int sceneValKind = kTValInvalid;
  std::string rawString;
};

struct SceneOp {
  double kind = 0.0;
  double a = 0.0;
  double b = 0.0;
  double c = 0.0;
};

struct EntrySummary {
  bool isObject = false;
  bool hasInvalidKey = false;
  bool hasTranslateX = false;
  bool hasTranslateY = false;
  bool hasScale = false;
  bool hasScaleX = false;
  bool hasScaleY = false;
  bool hasRotate = false;
  bool hasRotateZ = false;
  int keyCount = 0;
};

struct TransformRecord {
  uint8_t sources = 0, sampledSources = 0;
  bool hasOrigin = false;
  bool presentationLayer = false;
  bool resolvedMatrix = false;
  OriginAxis originX;
  OriginAxis originY;
  double originZ = 0.0;
  int sceneOriginModeX = kOriginCenter;
  double sceneOriginValueX = 0.0;
  int sceneOriginModeY = kOriginCenter;
  double sceneOriginValueY = 0.0;

  int authoredLength = 0;
  bool hasActiveTransform = false;
  bool hasNonTranslate = false;
  bool hasNonTranslateEntry = false;
  bool listBounded = true;
  bool sceneUnbounded = false;
  int sceneOpCount = 0;
  SceneOp sceneOps[peach_scene::kMaxTransformOps]{};
  double sceneTx = 0.0;
  double sceneTy = 0.0;

  std::vector<EntrySummary> entries;
  std::vector<TransformOp> ops;
  // One's composed entries, which a realm importing the scene replays
  std::vector<peach_style_entry> oneEntries;
  bool oneOwned = false;
  // the app's own transform while an animation presents over it. writing a transform drops it
  std::shared_ptr<const TransformRecord> presentedOver;
};

SlotRecords<TransformRecord> g_records;
TransformRecord g_scratch;
std::unordered_map<int, std::array<double, 4>> flexTransforms;
uint32_t g_oneOwnedCount = 0;

bool hasFlexTransform(int slot) {
  return !flexTransforms.empty() && flexTransforms.contains(slot);
}

TransformRecord& recordForWrite(int slot) {
  if (slot < 0) return g_scratch;
  const size_t need = static_cast<size_t>(slot) + 1;
  if (need > g_records.size()) ensureCapacity(need);
  markStyleRecordSlot(slot, kStyleFamilyTransform);
  return g_records.write(slot);
}

const TransformRecord& recordForRead(int slot) {
  static const TransformRecord kEmpty{};
  if (slot == -1) return g_scratch;
  if (slot < 0) return kEmpty;
  if (static_cast<size_t>(slot) >= g_records.size()) return kEmpty;
  return g_records.read(slot);
}

void resetTransformPart(TransformRecord& rec) {
  rec.resolvedMatrix = false;
  rec.authoredLength = 0;
  rec.hasActiveTransform = false;
  rec.hasNonTranslate = false;
  rec.hasNonTranslateEntry = false;
  rec.listBounded = true;
  rec.sceneUnbounded = false;
  rec.sceneOpCount = 0;
  rec.sceneTx = 0.0;
  rec.sceneTy = 0.0;
  rec.entries.clear();
  rec.ops.clear();
  rec.oneEntries.clear();
  if (rec.oneOwned && &rec != &g_scratch) --g_oneOwnedCount;
  rec.oneOwned = false;
  rec.presentedOver.reset();
}

void resetOriginPart(TransformRecord& rec) {
  rec.resolvedMatrix = false;
  rec.hasOrigin = false;
  rec.originX = OriginAxis{};
  rec.originY = OriginAxis{};
  rec.originZ = 0.0;
  rec.sceneOriginModeX = kOriginCenter;
  rec.sceneOriginValueX = 0.0;
  rec.sceneOriginModeY = kOriginCenter;
  rec.sceneOriginValueY = 0.0;
}

void resetRecord(TransformRecord& rec) {
  rec.sources = rec.sampledSources = 0;
  rec.presentationLayer = false;
  resetTransformPart(rec);
  resetOriginPart(rec);
  // retain only short lists for reuse by the next row
  if (rec.entries.capacity() > peach_scene::kMaxTransformOps ||
      rec.ops.capacity() > peach_scene::kMaxTransformOps ||
      rec.oneEntries.capacity() > peach_scene::kMaxTransformOps)
    rec = TransformRecord{};
}

bool isJsWhitespace(unsigned char ch) {
  return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
}

bool isWordChar(unsigned char ch) {
  return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
         (ch >= '0' && ch <= '9') || ch == '_';
}

bool isAsciiDigit(unsigned char ch) { return ch >= '0' && ch <= '9'; }

bool isAsciiAlpha(unsigned char ch) {
  return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

std::string_view trimView(std::string_view sv) {
  size_t start = 0;
  while (start < sv.size() && isJsWhitespace(static_cast<unsigned char>(sv[start]))) ++start;
  size_t end = sv.size();
  while (end > start && isJsWhitespace(static_cast<unsigned char>(sv[end - 1]))) --end;
  return sv.substr(start, end - start);
}

bool endsWith(std::string_view sv, std::string_view suffix) {
  return sv.size() >= suffix.size() &&
         sv.substr(sv.size() - suffix.size()) == suffix;
}

double parseJsFloatPrefix(std::string_view sv, bool* ok = nullptr) {
  std::string_view t = trimView(sv);
  if (t.empty()) {
    if (ok) *ok = false;
    return kNaN;
  }
  std::string buf(t);
  char* endPtr = nullptr;
  double v = std::strtod(buf.c_str(), &endPtr);
  if (endPtr == buf.c_str()) {
    if (ok) *ok = false;
    return kNaN;
  }
  if (ok) *ok = true;
  return v;
}

bool parseJsStrictNumber(std::string_view sv, double& out) {
  std::string_view t = trimView(sv);
  if (t.empty()) {
    out = 0.0;
    return true;
  }
  // match JS Number(): accept finite numbers or Infinity/-Infinity, reject trailing chars/hex gaps if invalid
  std::string buf(t);
  char* endPtr = nullptr;
  double v = std::strtod(buf.c_str(), &endPtr);
  if (endPtr != buf.c_str() + buf.size()) return false;
  out = v;
  return true;
}

bool isRotateOrSkewKey(int keyKind) {
  return keyKind == kTKeyRotateX || keyKind == kTKeyRotateY || keyKind == kTKeyRotate ||
         keyKind == kTKeyRotateZ || keyKind == kTKeySkewX || keyKind == kTKeySkewY;
}

bool isScaleKey(int keyKind) {
  return keyKind == kTKeyScale || keyKind == kTKeyScaleX || keyKind == kTKeyScaleY;
}

TransformKeyKind classifyKey(uint32_t key) {
  if (key == field("translateX")) return kTKeyTranslateX;
  if (key == field("translateY")) return kTKeyTranslateY;
  if (key == field("scale")) return kTKeyScale;
  if (key == field("scaleX")) return kTKeyScaleX;
  if (key == field("scaleY")) return kTKeyScaleY;
  if (key == field("perspective")) return kTKeyPerspective;
  if (key == field("rotateX")) return kTKeyRotateX;
  if (key == field("rotateY")) return kTKeyRotateY;
  if (key == field("rotate")) return kTKeyRotate;
  if (key == field("rotateZ")) return kTKeyRotateZ;
  if (key == field("skewX")) return kTKeySkewX;
  if (key == field("skewY")) return kTKeySkewY;
  if (key == field("matrix")) return kTKeyMatrix;
  return kTKeyUnknown;
}

TransformKeyKind classifyKey(std::string_view key) {
  uint32_t hash = 2166136261u;
  for (const unsigned char c : key) hash = (hash ^ c) * 16777619u;
  return classifyKey(hash);
}

struct ParsedLength {
  double value = 0.0;
  bool isPercent = false;
};

// matches /([+-]?\d+(\.\d+)?)([a-zA-Z]+|%)?/g
std::vector<ParsedLength> parseRegexLengths(std::string_view sv) {
  std::vector<ParsedLength> out;
  size_t i = 0;
  const size_t n = sv.size();
  while (i < n) {
    size_t start = i;
    if ((sv[i] == '+' || sv[i] == '-') && i + 1 < n &&
        isAsciiDigit(static_cast<unsigned char>(sv[i + 1]))) {
      ++i;
    }
    if (!isAsciiDigit(static_cast<unsigned char>(sv[i]))) {
      i = start + 1;
      continue;
    }
    while (i < n && isAsciiDigit(static_cast<unsigned char>(sv[i]))) ++i;
    if (i + 1 < n && sv[i] == '.' &&
        isAsciiDigit(static_cast<unsigned char>(sv[i + 1]))) {
      ++i;
      while (i < n && isAsciiDigit(static_cast<unsigned char>(sv[i]))) ++i;
    }
    std::string numStr(sv.substr(start, i - start));
    double val = std::strtod(numStr.c_str(), nullptr);
    bool pct = false;
    if (i < n && sv[i] == '%') {
      pct = true;
      ++i;
    } else if (i < n && isAsciiAlpha(static_cast<unsigned char>(sv[i]))) {
      while (i < n && isAsciiAlpha(static_cast<unsigned char>(sv[i]))) ++i;
    }
    out.push_back(ParsedLength{val, pct});
  }
  return out;
}

std::vector<double> parseMatrixRegexNumbers(std::string_view sv) {
  std::vector<double> out;
  size_t i = 0;
  const size_t n = sv.size();
  while (i < n) {
    size_t start = i;
    if ((sv[i] == '+' || sv[i] == '-') && i + 1 < n &&
        isAsciiDigit(static_cast<unsigned char>(sv[i + 1]))) {
      ++i;
    }
    if (!isAsciiDigit(static_cast<unsigned char>(sv[i]))) {
      i = start + 1;
      continue;
    }
    while (i < n && isAsciiDigit(static_cast<unsigned char>(sv[i]))) ++i;
    if (i + 1 < n && sv[i] == '.' &&
        isAsciiDigit(static_cast<unsigned char>(sv[i + 1]))) {
      ++i;
      while (i < n && isAsciiDigit(static_cast<unsigned char>(sv[i]))) ++i;
    }
    if (i < n && (sv[i] == 'e' || sv[i] == 'E')) {
      size_t end = i + 1;
      if (end < n && (sv[end] == '+' || sv[end] == '-')) ++end;
      const size_t digits = end;
      while (end < n && isAsciiDigit(static_cast<unsigned char>(sv[end]))) ++end;
      if (end != digits) i = end;
    }
    std::string numStr(sv.substr(start, i - start));
    out.push_back(std::strtod(numStr.c_str(), nullptr));
  }
  return out;
}

OriginAxis parseOriginAxisFromString(std::string_view sv) {
  if (sv == "left" || sv == "top") return OriginAxis{kAxisAbsolute, 0.0};
  if (sv == "right" || sv == "bottom") return OriginAxis{kAxisEnd, 0.0};
  if (sv == "center") return OriginAxis{kAxisCenter, 0.0};
  bool ok = false;
  double num = parseJsFloatPrefix(sv, &ok);
  if (endsWith(sv, "%")) {
    return OriginAxis{kAxisPercent, ok ? num : kNaN};
  }
  if (!ok) return OriginAxis{kAxisNaN, kNaN};
  return OriginAxis{kAxisAbsolute, num};
}

void computeSceneOrigin(const OriginAxis& axis, int& outMode, double& outVal) {
  switch (axis.kind) {
    case kAxisAbsolute:
      if (std::isfinite(axis.value)) {
        outMode = kOriginAbsolute;
        outVal = axis.value;
      } else {
        outMode = kOriginCenter;
        outVal = 0.0;
      }
      return;
    case kAxisPercent:
      outMode = kOriginPercent;
      outVal = std::isfinite(axis.value) ? axis.value : 50.0;
      return;
    case kAxisEnd:
      outMode = kOriginEnd;
      outVal = 0.0;
      return;
    case kAxisCenter:
    case kAxisNaN:
    default:
      outMode = kOriginCenter;
      outVal = 0.0;
      return;
  }
}

void applyOriginString(TransformRecord& rec, std::string_view sv) {
  rec.hasOrigin = true;
  std::string_view t = trimView(sv);
  std::string_view parts[3];
  int count = 0;
  if (t.empty()) {
    parts[0] = "";
    count = 1;
  } else {
    size_t i = 0;
    while (i < t.size()) {
      while (i < t.size() && isJsWhitespace(static_cast<unsigned char>(t[i]))) ++i;
      if (i >= t.size()) break;
      size_t start = i;
      while (i < t.size() && !isJsWhitespace(static_cast<unsigned char>(t[i]))) ++i;
      if (count < 3) parts[count++] = t.substr(start, i - start);
    }
  }
  if (count > 0 &&
      (parts[0] == "top" || parts[0] == "bottom" ||
       (count >= 2 && (parts[1] == "left" || parts[1] == "right")))) {
    std::string_view p0 = count >= 2 ? parts[1] : std::string_view("center");
    std::string_view p1 = parts[0];
    parts[0] = p0;
    parts[1] = p1;
    if (count < 2) count = 2;
  }
  rec.originX = count >= 1 ? parseOriginAxisFromString(parts[0]) : OriginAxis{kAxisCenter, 0.0};
  rec.originY = count >= 2 ? parseOriginAxisFromString(parts[1]) : OriginAxis{kAxisCenter, 0.0};
  if (count >= 3) {
    bool ok = false;
    double z = parseJsFloatPrefix(parts[2], &ok);
    rec.originZ = ok ? z : kNaN;
  } else {
    rec.originZ = 0.0;
  }
  computeSceneOrigin(rec.originX, rec.sceneOriginModeX, rec.sceneOriginValueX);
  computeSceneOrigin(rec.originY, rec.sceneOriginModeY, rec.sceneOriginValueY);
}

double resolveAxis(const OriginAxis& axis, double size) {
  switch (axis.kind) {
    case kAxisAbsolute:
      return axis.value;
    case kAxisPercent:
      return (axis.value * size) / 100.0;
    case kAxisEnd:
      return size;
    case kAxisCenter:
      return size / 2.0;
    case kAxisNaN:
    default:
      return kNaN;
  }
}

void parseTransformCssString(TransformRecord& rec, std::string_view str) {
  resetTransformPart(rec);
  const size_t n = str.size();
  size_t pos = 0;
  int entryIdx = 0;

  while (pos < n) {
    size_t openPos = str.find('(', pos);
    if (openPos == std::string_view::npos) break;
    size_t nameStart = openPos;
    while (nameStart > pos && isWordChar(static_cast<unsigned char>(str[nameStart - 1]))) {
      --nameStart;
    }
    if (nameStart == openPos) {
      pos = openPos + 1;
      continue;
    }
    size_t closePos = str.find(')', openPos + 1);
    if (closePos == std::string_view::npos) break;
    if (closePos == openPos + 1) {
      pos = openPos + 1;
      continue;
    }
    std::string_view key = str.substr(nameStart, openPos - nameStart);
    std::string_view args = str.substr(openPos + 1, closePos - openPos - 1);
    pos = closePos + 1;

    if (key == "matrix") {
      std::vector<double> values = parseMatrixRegexNumbers(args);
      if (!values.empty()) {
        TransformOp op;
        op.entryIndex = entryIdx++;
        op.keyKind = kTKeyMatrix;
        op.rawNonTranslate = true;
        op.matrixValid = (values.size() == 6 || values.size() == 16);
        op.sceneValKind = kTValInvalid;
        if (op.matrixValid) {
          op.matrixLen = static_cast<int>(values.size());
          for (int k = 0; k < op.matrixLen; ++k) {
            op.matrixVals[k] = values[k];
            if (!std::isfinite(values[k])) op.matrixValid = false;
          }
        }
        rec.ops.push_back(op);
      }
    } else if (key == "translate" || key == "translate3d") {
      std::vector<ParsedLength> values = parseRegexLengths(args);
      if (key == "translate") {
        if (values.size() == 1) values.push_back(ParsedLength{0.0, false});
        if (values.size() != 2) {
          resetTransformPart(rec);
          return;
        }
      } else if (values.size() != 3) {
        resetTransformPart(rec);
        return;
      }
      for (int axis = 0; axis < 2; ++axis) {
        TransformOp op;
        op.entryIndex = entryIdx++;
        op.keyKind = axis == 0 ? kTKeyTranslateX : kTKeyTranslateY;
        op.isPercent = values[axis].isPercent;
        op.hasNumericVal = true;
        op.hasFiniteNum = std::isfinite(values[axis].value);
        op.num = values[axis].value;
        op.rawNonTranslate = false;
        op.sceneValKind = op.isPercent ? kTValString : kTValNumber;
        if (op.isPercent) {
          char buf[64];
          std::snprintf(buf, sizeof(buf), "%.15g%%", values[axis].value);
          op.rawString = buf;
        }
        rec.ops.push_back(op);
      }
    } else if (key == "translateX" || key == "translateY" || key == "perspective") {
      std::vector<ParsedLength> lengths = parseRegexLengths(args);
      if (!lengths.empty()) {
        TransformOp op;
        op.entryIndex = entryIdx++;
        op.keyKind = classifyKey(key);
        op.isPercent = (op.keyKind == kTKeyPerspective && lengths[0].isPercent);
        op.hasNumericVal = true;
        op.hasFiniteNum = std::isfinite(lengths[0].value);
        op.num = lengths[0].value;
        op.rawNonTranslate = (op.keyKind == kTKeyPerspective);
        op.sceneValKind = kTValNumber;
        rec.ops.push_back(op);
      }
    } else {
      TransformOp op;
      op.entryIndex = entryIdx++;
      op.keyKind = classifyKey(key);
      double numericVal = 0.0;
      if (parseJsStrictNumber(args, numericVal)) {
        op.isStringAngle = false;
        op.endsWithRad = false;
        op.hasNumericVal = true;
        op.hasFiniteNum = std::isfinite(numericVal);
        op.num = numericVal;
        op.sceneValKind = kTValNumber;
        if (isScaleKey(op.keyKind)) {
          op.rawNonTranslate = (numericVal != 1.0);
        } else if (isRotateOrSkewKey(op.keyKind)) {
          op.rawNonTranslate = (numericVal != 0.0);
        } else {
          op.rawNonTranslate = true;
        }
      } else {
        op.isStringAngle = true;
        std::string_view trimmed = trimView(args);
        op.endsWithRad = endsWith(trimmed, "rad");
        op.isPercent = endsWith(trimmed, "%");
        op.rawString.assign(args.data(), args.size());
        bool ok = false;
        double parsed = parseJsFloatPrefix(args, &ok);
        op.num = ok ? parsed : kNaN;
        op.hasNumericVal = ok && std::isfinite(parsed);
        op.hasFiniteNum = op.hasNumericVal;
        op.sceneValKind = kTValString;
        if (isRotateOrSkewKey(op.keyKind) && ok && parsed == 0.0) {
          op.rawNonTranslate = false;
        } else {
          op.rawNonTranslate = true;
        }
      }
      rec.ops.push_back(op);
    }
  }
  rec.authoredLength = entryIdx;
  rec.entries.resize(static_cast<size_t>(entryIdx));
  for (int i = 0; i < entryIdx; ++i) rec.entries[i].isObject = true;
}

double readSceneScalar(const TransformOp& op, double fallback) {
  if (op.sceneValKind == kTValNumber) {
    return std::isfinite(op.num) ? op.num : fallback;
  }
  if (op.sceneValKind == kTValString) {
    return std::isfinite(op.num) ? op.num : fallback;
  }
  if (op.sceneValKind == kTValObjectInner && op.hasFallbackNum && std::isfinite(op.fallbackNum)) {
    return op.fallbackNum;
  }
  return fallback;
}

double readSceneRotateRadians(const TransformOp& op) {
  if (op.sceneValKind == kTValNumber) {
    return std::isfinite(op.num) ? op.num : 0.0;
  }
  if (op.sceneValKind == kTValString) {
    if (!std::isfinite(op.num)) return 0.0;
    return op.endsWithRad ? op.num : op.num * (kPi / 180.0);
  }
  return 0.0;
}

void finalizeTransform(TransformRecord& rec) {
  rec.hasActiveTransform = rec.authoredLength > 0;
  rec.hasNonTranslate = false;
  rec.hasNonTranslateEntry = false;
  rec.listBounded = true;
  rec.sceneUnbounded = false;
  rec.sceneOpCount = 0;
  rec.sceneTx = 0.0;
  rec.sceneTy = 0.0;

  if (static_cast<int>(rec.entries.size()) < rec.authoredLength) {
    rec.entries.resize(static_cast<size_t>(rec.authoredLength));
  }
  for (auto& e : rec.entries) {
    e = EntrySummary{};
  }
  for (const auto& op : rec.ops) {
    if (op.rawNonTranslate) rec.hasNonTranslate = true;
    if (op.entryIndex < 0 || op.entryIndex >= rec.authoredLength) continue;
    auto& e = rec.entries[op.entryIndex];
    if (op.keyKind == kTKeyNonObject) {
      e.isObject = false;
      continue;
    }
    e.isObject = true;
    if (op.keyKind == kTKeyEmpty) continue;
    e.keyCount++;
    switch (op.keyKind) {
      case kTKeyTranslateX:
        e.hasTranslateX = true;
        if (op.sceneValKind == kTValNumber && std::isfinite(op.num)) rec.sceneTx += op.num;
        break;
      case kTKeyTranslateY:
        e.hasTranslateY = true;
        if (op.sceneValKind == kTValNumber && std::isfinite(op.num)) rec.sceneTy += op.num;
        break;
      case kTKeyScale:
        e.hasScale = true;
        break;
      case kTKeyScaleX:
        e.hasScaleX = true;
        break;
      case kTKeyScaleY:
        e.hasScaleY = true;
        break;
      case kTKeyRotate:
        e.hasRotate = true;
        break;
      case kTKeyRotateZ:
        e.hasRotateZ = true;
        break;
      default:
        e.hasInvalidKey = true;
        break;
    }
  }
  for (int idx = 0; idx < rec.authoredLength; ++idx) {
    const auto& e = rec.entries[idx];
    if (e.isObject && !e.hasTranslateX && !e.hasTranslateY) {
      rec.hasNonTranslateEntry = true;
      break;
    }
  }

  auto entryBounded = [](const EntrySummary& e) -> bool {
    if (e.hasInvalidKey) return false;
    const int txCount = (e.hasTranslateX ? 1 : 0) + (e.hasTranslateY ? 1 : 0);
    if (txCount == e.keyCount) return true;
    const int scaleAxisCount = (e.hasScaleX ? 1 : 0) + (e.hasScaleY ? 1 : 0);
    if (scaleAxisCount == e.keyCount) return true;
    if (e.keyCount == 1 && (e.hasScale || e.hasRotate || e.hasRotateZ)) return true;
    return false;
  };

  // match scene-table.ts transformListBounded
  int boundedCount = 0;
  for (int idx = 0; idx < rec.authoredLength; ++idx) {
    const auto& e = rec.entries[idx];
    if (!e.isObject) continue;
    if (!entryBounded(e) || boundedCount == peach_scene::kMaxTransformOps) {
      rec.listBounded = false;
      break;
    }
    boundedCount++;
  }

  // match scene-table.ts writeStyle op encoding
  // collect first op per (entryIndex, keyKind) just like `entry.translateX` / `entry.scale`
  for (int idx = 0; idx < rec.authoredLength; ++idx) {
    const auto& e = rec.entries[idx];
    if (!e.isObject) continue;
    if (!entryBounded(e) || rec.sceneOpCount == peach_scene::kMaxTransformOps) {
      rec.sceneUnbounded = true;
      break;
    }
    const TransformOp* txOp = nullptr;
    const TransformOp* tyOp = nullptr;
    const TransformOp* scaleOp = nullptr;
    const TransformOp* scaleXOp = nullptr;
    const TransformOp* scaleYOp = nullptr;
    const TransformOp* rotOp = nullptr;
    const TransformOp* rotZOp = nullptr;
    for (const auto& op : rec.ops) {
      if (op.entryIndex != idx) continue;
      switch (op.keyKind) {
        case kTKeyTranslateX: txOp = &op; break;
        case kTKeyTranslateY: tyOp = &op; break;
        case kTKeyScale: scaleOp = &op; break;
        case kTKeyScaleX: scaleXOp = &op; break;
        case kTKeyScaleY: scaleYOp = &op; break;
        case kTKeyRotate: rotOp = &op; break;
        case kTKeyRotateZ: rotZOp = &op; break;
        default: break;
      }
    }
    SceneOp& sop = rec.sceneOps[rec.sceneOpCount];
    if (txOp || tyOp) {
      sop.kind = peach_scene::kOpTranslate;
      int pct = 0;
      if (txOp && txOp->isPercent) {
        sop.a = std::isfinite(txOp->num) ? txOp->num : 0.0;
        pct |= peach_scene::kPctA;
      } else {
        sop.a = txOp ? readSceneScalar(*txOp, 0.0) : 0.0;
      }
      if (tyOp && tyOp->isPercent) {
        sop.b = std::isfinite(tyOp->num) ? tyOp->num : 0.0;
        pct |= peach_scene::kPctB;
      } else {
        sop.b = tyOp ? readSceneScalar(*tyOp, 0.0) : 0.0;
      }
      sop.c = static_cast<double>(pct);
    } else if (scaleOp || scaleXOp || scaleYOp) {
      sop.kind = peach_scene::kOpScale;
      const TransformOp* sx = scaleXOp ? scaleXOp : scaleOp;
      const TransformOp* sy = scaleYOp ? scaleYOp : scaleOp;
      sop.a = sx ? readSceneScalar(*sx, 1.0) : 1.0;
      sop.b = sy ? readSceneScalar(*sy, 1.0) : 1.0;
      sop.c = 0.0;
    } else if (rotOp || rotZOp) {
      const TransformOp* r = rotOp ? rotOp : rotZOp;
      sop.kind = kOpRotate;
      sop.a = readSceneRotateRadians(*r);
      sop.b = 0.0;
      sop.c = kTrigResidue;
    } else {
      rec.sceneUnbounded = true;
      break;
    }
    rec.sceneOpCount++;
  }
}

double snappedSin(double rad) {
  double v = std::sin(rad);
  return std::abs(v) < kTrigResidue ? 0.0 : v;
}

double snappedCos(double rad) {
  double v = std::cos(rad);
  return std::abs(v) < kTrigResidue ? 0.0 : v;
}

}  // namespace

void ensureTransformCapacity(size_t capacity) {
  if (capacity > g_records.size()) g_records.resize(capacity);
}

bool hasTransformStyleState(int slot) {
  const auto& rec = recordForRead(slot);
  return rec.authoredLength > 0 || rec.sceneOpCount > 0 || rec.sceneUnbounded ||
         rec.presentationLayer || rec.hasOrigin;
}

void retireTransformSlot(int slot) {
  if (!flexTransforms.empty()) flexTransforms.erase(slot);
  if (slot < 0 || static_cast<size_t>(slot) >= g_records.size()) return;
  g_records.resetWith(slot, resetRecord);
}

double scrollAxisScale(int slot, bool horizontal, double scale) {
  const auto& record = recordForRead(slot);
  for (int entry = 0; entry < record.authoredLength; ++entry) {
    double uniform = 1, axis = 1;
    for (const auto& op : record.ops) {
      if (op.entryIndex != entry) continue;
      if (op.keyKind == kTKeyScale)
        uniform = op.sceneValKind == kTValNumber && std::isfinite(op.num) ? op.num : 1;
      if (op.keyKind == (horizontal ? kTKeyScaleX : kTKeyScaleY))
        axis = op.sceneValKind == kTValNumber && std::isfinite(op.num) ? op.num : 1;
      // a native view's layer commits its flip as a matrix
      if (op.keyKind == kTKeyMatrix && op.matrixValid) {
        const double value = op.matrixVals[horizontal ? 0 : op.matrixLen == 16 ? 5 : 3];
        if (value != 0) axis = value;
      }
    }
    scale *= uniform;
    scale *= axis;
  }
  return scale;
}
std::vector<std::pair<const char*, double>> numericTransformEntries(int slot) {
  static const char* names[] = {"", "translateX", "translateY", "scale", "scaleX", "scaleY",
    "perspective", "rotateX", "rotateY", "rotate", "rotateZ", "skewX", "skewY"};
  std::vector<std::pair<const char*, double>> result;
  for (const auto& op : recordForRead(slot).ops) {
    if (op.sceneValKind == kTValNumber && op.keyKind > 0 && op.keyKind < kTKeyMatrix && op.num != 0)
      result.emplace_back(names[op.keyKind], op.num);
    // a native view's layer commits its transform as a matrix
    if (op.keyKind != kTKeyMatrix || !op.matrixValid) continue;
    const auto& m = op.matrixVals;
    const int row = op.matrixLen == 16 ? 4 : 2, origin = op.matrixLen == 16 ? 12 : 4;
    const double angle = std::atan2(m[1], m[0]);
    const double x = std::hypot(m[0], m[1]);
    const double y = x ? (m[0] * m[row + 1] - m[1] * m[row]) / x : std::hypot(m[row], m[row + 1]);
    const auto add = [&](const char* name, double value, double rest) {
      if (std::abs(value - rest) > 1e-9) result.emplace_back(name, value);
    };
    add("translateX", m[origin], 0);
    add("translateY", m[origin + 1], 0);
    add("rotate", angle, 0);
    if (std::abs(x - y) <= 1e-9) add("scale", x, 1);
    else {
      add("scaleX", x, 1);
      add("scaleY", y, 1);
    }
  }
  return result;
}

namespace {

// an op item's value[3] bits
constexpr int kItemRawObject = 1;
constexpr int kItemRawString = 2;
constexpr int kItemRawZeroScaleOrAngle = 4;
constexpr int kItemObjectInner = 8;
constexpr int kItemHasFallback = 16;
// a number item that is not finite: value[0] is its sign, 0 for NaN
constexpr int kItemNonFinite = 32;
constexpr int kItemPercent = 128;

double finiteSign(double value) { return value > 0 ? 1 : value < 0 ? -1 : 0; }

double nonFinite(double sign) { return sign > 0 ? INFINITY : sign < 0 ? -INFINITY : kNaN; }

bool isIndex(double value, double limit) {
  return value >= 0 && value <= limit && std::floor(value) == value;
}

const peach_style_entry* nextItem(const peach_style_entry* item, const peach_style_entry* end) {
  return item + styleSpan(item, static_cast<size_t>(end - item));
}

bool validOpItem(const peach_style_entry& item) {
  if (item.field != field("transform")) return false;
  if (!isIndex(item.value[1], 1e9) || !isIndex(item.value[2], kTKeyTranslatePair) ||
      !isIndex(item.value[3], 255))
    return false;
  if (static_cast<int>(item.value[2]) == kTKeyTranslatePair) {
    return item.unit == PEACH_STYLE_NUMBER;
  }
  if (static_cast<int>(item.value[2]) == kTKeyMatrix) {
    const double length = item.value[0];
    return item.unit == PEACH_STYLE_NUMBERS && length <= 16;
  }
  return item.unit == PEACH_STYLE_NUMBER || item.unit == PEACH_STYLE_TEXT ||
         item.unit == PEACH_STYLE_UNSET;
}

bool validOriginPart(const peach_style_entry& part) {
  if (part.field != field("transformOrigin")) return false;
  if (part.unit == PEACH_STYLE_UNSET) return part.value[0] == 0 || part.value[0] == 1;
  if (part.unit == PEACH_STYLE_NUMBER) return part.value[1] == 0 || part.value[1] == 1;
  return part.unit == PEACH_STYLE_TEXT;
}

void parseStringOp(TransformOp& op, std::string_view sv) {
  op.rawString.assign(sv.data(), sv.size());
  op.isStringAngle = true;
  std::string_view t = trimView(sv);
  op.endsWithRad = endsWith(t, "rad");
  op.isPercent = endsWith(t, "%");
  bool ok = false;
  double parsed = parseJsFloatPrefix(sv, &ok);
  op.num = ok ? parsed : kNaN;
  op.hasNumericVal = ok && std::isfinite(parsed);
  op.hasFiniteNum = op.hasNumericVal;
}

TransformOp opFromItem(const peach_style_entry& item) {
  TransformOp op;
  op.entryIndex = static_cast<int>(item.value[1]);
  op.keyKind = static_cast<int>(item.value[2]);
  const int flags = static_cast<int>(item.value[3]);
  op.rawNullish = (flags & 64) != 0;
  if (op.keyKind == kTKeyMatrix) {
    const int len = static_cast<int>(item.value[0]);
    op.rawNonTranslate = true;
    op.matrixValid = len == 6 || len == 16;
    if (op.matrixValid) {
      op.matrixLen = len;
      const double* values = styleNumbers(item);
      for (int i = 0; i < len; ++i) {
        op.matrixVals[i] = values[i];
        if (!std::isfinite(values[i])) op.matrixValid = false;
      }
    }
    op.sceneValKind = op.matrixValid ? kTValMatrixValid : kTValMatrixInvalid;
    return op;
  }
  if (item.unit == PEACH_STYLE_TEXT) {
    op.sceneValKind = kTValString;
    parseStringOp(op, styleText(item));
  } else if (item.unit == PEACH_STYLE_NUMBER && (flags & kItemObjectInner)) {
    op.sceneValKind = kTValObjectInner;
    op.hasFallbackNum = (flags & kItemHasFallback) != 0;
    op.fallbackNum = item.value[0];
  } else if (item.unit == PEACH_STYLE_NUMBER) {
    op.sceneValKind = kTValNumber;
    op.num = (flags & kItemNonFinite) ? nonFinite(item.value[0]) : item.value[0];
    op.hasNumericVal = std::isfinite(op.num);
    op.hasFiniteNum = op.hasNumericVal;
    op.isPercent = op.keyKind == kTKeyPerspective && (flags & kItemPercent);
  }
  if (op.keyKind == kTKeyTranslateX || op.keyKind == kTKeyTranslateY ||
      op.keyKind == kTKeyEmpty || op.keyKind == kTKeyNonObject) {
    op.rawNonTranslate = false;
  } else if (flags & kItemRawObject) {
    op.rawNonTranslate = true;
  } else if (flags & kItemRawZeroScaleOrAngle) {
    op.rawNonTranslate = false;
  } else if (isScaleKey(op.keyKind)) {
    op.rawNonTranslate =
        (flags & kItemRawString) || op.sceneValKind != kTValNumber || op.num != 1.0;
  } else if (isRotateOrSkewKey(op.keyKind)) {
    op.rawNonTranslate =
        (op.sceneValKind == kTValNumber || op.sceneValKind == kTValString) ? (op.num != 0.0) : true;
  } else {
    op.rawNonTranslate = true;
  }
  return op;
}

// a number part with value[1] set is not finite, value[0] its sign
double originPartNumber(const peach_style_entry& part) {
  return part.value[1] ? nonFinite(part.value[0]) : part.value[0];
}

OriginAxis originPartAxis(const peach_style_entry& part) {
  if (part.unit == PEACH_STYLE_NUMBER) return OriginAxis{kAxisAbsolute, originPartNumber(part)};
  if (part.unit == PEACH_STYLE_TEXT) return parseOriginAxisFromString(styleText(part));
  return OriginAxis{kAxisCenter, 0.0};
}

double originPartZ(const peach_style_entry& part) {
  if (part.unit == PEACH_STYLE_NUMBER) return originPartNumber(part);
  if (part.unit == PEACH_STYLE_TEXT) return parseJsFloatPrefix(styleText(part));
  // unset (0) leaves z at 0; any other value (1) is not a length
  return part.value[0] == 0 ? 0.0 : kNaN;
}

void setOrigin(TransformRecord& rec, const peach_style_entry* entry, size_t count) {
  resetOriginPart(rec);
  if (entry->unit == PEACH_STYLE_UNSET) return;
  rec.hasOrigin = true;
  if (entry->unit == PEACH_STYLE_TEXT) {
    applyOriginString(rec, styleText(*entry));
    return;
  }
  // a list of x, y and z, or no parts for an origin that is neither a string nor an array
  if (entry->value[0] != 3) return;
  const peach_style_entry* end = entry + count;
  const peach_style_entry* x = entry + 1;
  const peach_style_entry* y = nextItem(x, end);
  const peach_style_entry* z = nextItem(y, end);
  rec.originX = originPartAxis(*x);
  rec.originY = originPartAxis(*y);
  rec.originZ = originPartZ(*z);
  computeSceneOrigin(rec.originX, rec.sceneOriginModeX, rec.sceneOriginValueX);
  computeSceneOrigin(rec.originY, rec.sceneOriginModeY, rec.sceneOriginValueY);
}

void setTransform(TransformRecord& rec, const peach_style_entry* entry, size_t count) {
  resetTransformPart(rec);
  if (entry->unit == PEACH_STYLE_TEXT) {
    parseTransformCssString(rec, styleText(*entry));
  } else if (entry->unit == PEACH_STYLE_LIST) {
    rec.authoredLength = static_cast<int>(entry->value[1]);
    const peach_style_entry* end = entry + count;
    int expanded = 0;
    for (const peach_style_entry* item = entry + 1; item < end; item = nextItem(item, end)) {
      if (static_cast<int>(item->value[2]) == kTKeyTranslatePair) {
        if (item->value[0] != 2) {
          resetTransformPart(rec);
          return;
        }
        const peach_style_entry* x = nextItem(item, end);
        const peach_style_entry* y = nextItem(x, end);
        TransformOp tx = opFromItem(*x);
        TransformOp ty = opFromItem(*y);
        tx.entryIndex = static_cast<int>(item->value[1]) + expanded;
        ty.entryIndex = tx.entryIndex + 1;
        rec.ops.push_back(std::move(tx));
        rec.ops.push_back(std::move(ty));
        item = y;
        ++expanded;
      } else {
        TransformOp op = opFromItem(*item);
        op.entryIndex += expanded;
        rec.ops.push_back(std::move(op));
      }
    }
    rec.authoredLength += expanded;
  }
  finalizeTransform(rec);
}

}  // namespace

bool stageTransformStyle(int slot, const peach_paint::PaintStyleFacts& style, unsigned sampleFlags) {
  using namespace peach_paint;
  constexpr auto transform = field("transform"), origin = field("transformOrigin");
  const auto* transformKey = style.key(transform);
  const auto* originKey = style.key(origin);
  const auto staticKey = [](const PaintKey* key) {
    return !key || ((key->flags & kKeySnapshot) && !(key->flags & (kKeyAccessor | kKeyLive)));
  };
  if (!sampleFlags && ((style.flags & kAnimatedStyle) || style.laneIdentity ||
      !staticKey(transformKey) || !staticKey(originKey))) return false;

  const PaintValue empty;
  const auto& input = transformKey ? transformKey->value : empty;
  const auto& pivot = originKey ? originKey->value : empty;
  const bool hasTransform = input.kind == kString || (input.kind == kArray && !input.elements.empty());
  const bool hasOrigin = pivot.kind != kUndefined && pivot.kind != kNull;
  const unsigned family = sampleFlags & kTransformSampleNoCache ? 0 : 64;
  constexpr unsigned needsClear = 1, authoredPresence = 1u << 8, sampled = 1u << 9;
  const bool dynamic = (sampleFlags & kTransformSampleDynamic) != 0;
  const bool wireSample = (sampleFlags & kTransformSampleWire) != 0;
  if (!family && slot >= 0) peach_style_family_cache(slot, 64, 2);
  if (!hasTransform && !hasOrigin && family && !peach_style_family_cache(slot, family, needsClear) &&
      !recordForRead(slot).sources) return true;

  std::vector<peach_style_entry> entries;
  entries.reserve(5 + input.elements.size());
  if (!hasOrigin) entries.push_back({origin, PEACH_STYLE_UNSET, {}});
  else if (pivot.kind == kString) appendStyleText(entries, origin, pivot.text, 0, 0, dynamic);
  else if (pivot.kind == kArray) {
    entries.push_back({origin, PEACH_STYLE_LIST, {3, 0, 0, double(dynamic)}});
    for (size_t axis = 0; axis < 3; ++axis) {
      const auto& part = axis < pivot.elements.size() ? pivot.elements[axis] : empty;
      if (part.kind == kNumber) {
        const bool finite = std::isfinite(part.number);
        entries.push_back({origin, PEACH_STYLE_NUMBER, {finite ? part.number : finiteSign(part.number), double(!finite)}});
      } else if (part.kind == kString) appendStyleText(entries, origin, part.text);
      else {
        const bool nonNull = part.kind != kUndefined && part.kind != kNull;
        if (nonNull && !sampleFlags) return false;
        entries.push_back({origin, PEACH_STYLE_UNSET, {double(nonNull)}});
      }
    }
  } else if (pivot.kind == kObject && !sampleFlags) return false;
  else entries.push_back({origin, PEACH_STYLE_LIST, {0, 0, 0, double(dynamic)}});

  if (!hasTransform) entries.push_back({transform, PEACH_STYLE_UNSET, {}});
  else if (input.kind == kString) appendStyleText(entries, transform, input.text, 0, 0, dynamic);
  else {
    const size_t header = entries.size();
    entries.push_back({transform, PEACH_STYLE_LIST, {0, double(input.elements.size()), 0, double(dynamic)}});
    size_t operations = 0;
    const auto append = [&](int kind, const PaintValue& value, double index, int flags) {
      ++operations;
      if (kind == kTKeyMatrix) {
        const size_t count = value.kind == kArray && value.elements.size() <= 16 ? value.elements.size() : 0;
        entries.push_back({transform, PEACH_STYLE_NUMBERS, {double(count), index, double(kind)}});
        const size_t start = entries.size();
        entries.resize(start + (count * sizeof(double) + sizeof(peach_style_entry) - 1) / sizeof(peach_style_entry));
        auto* numbers = reinterpret_cast<double*>(entries.data() + start);
        for (size_t part = 0; part < count; ++part)
          numbers[part] = value.elements[part].kind == kNumber ? value.elements[part].number : kNaN;
      } else if (value.kind == kString) {
        appendStyleText(entries, transform, value.text, index, kind, flags);
      } else if (value.kind == kNumber) {
        const bool finite = std::isfinite(value.number);
        entries.push_back({transform, PEACH_STYLE_NUMBER, {finite ? value.number : finiteSign(value.number), index, double(kind), double(finite ? flags : flags | kItemNonFinite)}});
      } else entries.push_back({transform, PEACH_STYLE_UNSET, {0, index, double(kind), double(flags)}});
    };
    const auto add = [&](int kind, const PaintValue& source, double index) {
      if (wireSample && source.kind == kArray && source.elements.size() == 2) {
        append(kind, source.elements[1], index, int(source.elements[0].number));
        return true;
      }
      if (kind == kTKeyMatrix) {
        if (source.kind != kArray || std::any_of(source.elements.begin(), source.elements.end(),
              [](const PaintValue& part) { return part.kind != kNumber; })) return false;
      } else if (source.kind == kObject || source.kind == kArray || source.kind == kPaintFunction) return false;
      const int flags = source.kind == kString ? kItemRawString :
          source.kind == kNull || source.kind == kUndefined ? 64 : 0;
      append(kind, source, index, flags);
      return true;
    };
    for (size_t index = 0; index < input.elements.size(); ++index) {
      const auto& op = input.elements[index];
      if (op.kind != kObject) { append(kTKeyNonObject, empty, index, 0); continue; }
      if (op.members.empty()) { append(kTKeyEmpty, empty, index, 0); continue; }
      if (op.members.size() != op.elements.size()) return false;
      if (auto pair = op.members.find(field("translate")); pair != op.members.end()) {
        const auto& parts = pair->second;
        const size_t sampleOffset = wireSample ? 1 : 0;
        if (parts.kind != kArray || parts.elements.size() != 2 + sampleOffset) return false;
        ++operations;
        const double length = wireSample ? parts.elements[0].number : 2;
        entries.push_back({transform, PEACH_STYLE_NUMBER, {length, double(index), kTKeyTranslatePair}});
        if (!add(kTKeyTranslateX, parts.elements[sampleOffset], index) ||
            !add(kTKeyTranslateY, parts.elements[sampleOffset + 1], index)) return false;
        continue;
      }
      for (const auto& key : op.elements) {
        const auto id = key.kind == kString ? paintField(key.text.c_str()) : static_cast<uint32_t>(key.number);
        const auto& value = op.get(id);
        const auto kind = classifyKey(id);
        if (!add(kind, value, index)) return false;
      }
    }
    entries[header].value[0] = double(operations);
  }
  return peach_core_scene::stageStyleFamily(slot, entries.data(), entries.size() * sizeof(peach_style_entry),
      family | (hasTransform || hasOrigin ? authoredPresence | (dynamic ? sampled : 0) : 0)) == PEACH_OK;
}

bool transformStyleOwns(uint32_t f) {
  return f == field("transform") || f == field("transformOrigin") ||
      f == field("_presentationLayerTransform");
}

bool transformStyleValid(const peach_style_entry* entry, size_t count) {
  const uint32_t unit = entry->unit;
  if (entry->field == field("_presentationLayerTransform")) {
    return unit == PEACH_STYLE_UNSET ||
        (unit == PEACH_STYLE_NUMBER && count == 1 && (entry->value[0] == 0 || entry->value[0] == 1));
  }
  if (unit == PEACH_STYLE_UNSET || unit == PEACH_STYLE_TEXT) return true;
  if (unit != PEACH_STYLE_LIST) return false;
  const peach_style_entry* end = entry + count;
  const bool origin = entry->field == field("transformOrigin");
  if (origin ? entry->value[0] != 0 && entry->value[0] != 3 : !isIndex(entry->value[1], 1e9))
    return false;
  for (const peach_style_entry* item = entry + 1; item < end; item = nextItem(item, end)) {
    if (!(origin ? validOriginPart(*item) : validOpItem(*item))) return false;
    if (!origin && static_cast<int>(item->value[2]) == kTKeyTranslatePair) {
      const peach_style_entry* x = nextItem(item, end);
      if (x == end || x->value[2] != static_cast<double>(kTKeyTranslateX) || !validOpItem(*x)) return false;
      const peach_style_entry* y = nextItem(x, end);
      if (y == end || y->value[2] != static_cast<double>(kTKeyTranslateY) || !validOpItem(*y)) return false;
      item = y;
    }
  }
  return true;
}

void transformStyleSet(int slot, const peach_style_entry* entry, size_t count) {
  TransformRecord& rec = recordForWrite(slot);
  if (entry->field == field("_presentationLayerTransform")) {
    rec.presentationLayer = entry->unit == PEACH_STYLE_NUMBER && entry->value[0] != 0;
    return;
  }
  const bool origin = entry->field == field("transformOrigin");
  if (origin) setOrigin(rec, entry, count);
  else setTransform(rec, entry, count);
  const unsigned part = origin ? 2 : 1;
  rec.sources = (rec.sources & ~part) | (entry->unit != PEACH_STYLE_UNSET ? part : 0);
  rec.sampledSources = (rec.sampledSources & ~part) | (entry->value[3] ? part : 0);
}

bool transformUsesNativeInput(int slot) {
  const auto* record = slot < 0 ? nullptr : g_records.find(slot);
  return record && record->sources && !record->sampledSources;
}

void setOneTransform(int slot, const peach_style_entry* entries, size_t count) {
  TransformRecord& rec = recordForWrite(slot);
  resetTransformPart(rec);
  int entryIdx = 0;
  const auto pushScalar = [&](int keyKind, double value, bool percent = false, bool nonTranslate = true) {
    TransformOp op;
    op.entryIndex = entryIdx++;
    op.keyKind = keyKind;
    op.isPercent = percent;
    op.hasNumericVal = std::isfinite(value);
    op.hasFiniteNum = op.hasNumericVal;
    op.num = value;
    op.rawNonTranslate = nonTranslate;
    op.sceneValKind = percent ? kTValString : kTValNumber;
    rec.ops.push_back(std::move(op));
  };
  const auto pushMatrix16 = [&](const double m[16]) {
    TransformOp op;
    op.entryIndex = entryIdx++;
    op.keyKind = kTKeyMatrix;
    op.rawNonTranslate = true;
    op.matrixLen = 16;
    op.matrixValid = true;
    for (int i = 0; i < 16; ++i) {
      op.matrixVals[i] = m[i];
      if (!std::isfinite(m[i])) op.matrixValid = false;
    }
    op.sceneValKind = op.matrixValid ? kTValMatrixValid : kTValMatrixInvalid;
    rec.ops.push_back(std::move(op));
  };
  for (size_t i = 0; i < count; ++i) {
    const auto& entry = entries[i];
    if (entry.unit == PEACH_STYLE_UNSET) {
      resetTransformPart(rec);
      entryIdx = 0;
      continue;
    }
    const double* v = entry.value;
    if (entry.unit == 0) {
      const int kind = static_cast<int>(v[0]);
      if (kind == 2) {
        pushScalar(kTKeyScaleX, v[1], false, v[1] != 1.0);
        const double sy = v[2] != 0.0 ? v[2] : v[1];
        pushScalar(kTKeyScaleY, sy, false, sy != 1.0);
      } else if (kind == 3) {
        pushScalar(kTKeyRotateZ, v[1], false, v[1] != 0.0);
      } else {
        pushScalar(kTKeyTranslateX, kind == 1 ? v[1] : v[0], false, false);
        pushScalar(kTKeyTranslateY, kind == 1 ? v[2] : v[1], false, false);
      }
    } else if (entry.unit == 1) {
      const int pct = static_cast<int>(v[2]);
      pushScalar(kTKeyTranslateX, v[0], (pct & 1) != 0, false);
      pushScalar(kTKeyTranslateY, v[1], (pct & 2) != 0, false);
    } else if (entry.unit == 2) {
      pushScalar(kTKeyScaleX, v[0], false, v[0] != 1.0);
      pushScalar(kTKeyScaleY, v[1], false, v[1] != 1.0);
    } else if (entry.unit == 3) {
      pushScalar(kTKeyRotateZ, v[0], false, v[0] != 0.0);
    } else if (entry.unit >= PEACH_TRANSFORM_MATRIX_0 && entry.unit <= PEACH_TRANSFORM_MATRIX_3) {
      if (i + 3 < count) {
        double m[16]{};
        for (int col = 0; col < 4; ++col) std::copy_n(entries[i + col].value, 4, m + col * 4);
        pushMatrix16(m);
        i += 3;
      }
    } else if (entry.unit == PEACH_TRANSFORM_TRANSLATE_X) {
      pushScalar(kTKeyTranslateX, v[0], false, false);
    } else if (entry.unit == PEACH_TRANSFORM_TRANSLATE_Y) {
      pushScalar(kTKeyTranslateY, v[0], false, false);
    } else if (entry.unit == PEACH_TRANSFORM_TRANSLATE_Z) {
      double m[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, v[0], 1};
      pushMatrix16(m);
    } else if (entry.unit == PEACH_TRANSFORM_SCALE_X) {
      pushScalar(kTKeyScaleX, v[0], false, v[0] != 1.0);
    } else if (entry.unit == PEACH_TRANSFORM_SCALE_Y) {
      pushScalar(kTKeyScaleY, v[0], false, v[0] != 1.0);
    } else if (entry.unit == PEACH_TRANSFORM_SCALE_Z) {
      double m[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, v[0], 0, 0, 0, 0, 1};
      pushMatrix16(m);
    } else if (entry.unit == PEACH_TRANSFORM_ROTATE_X) {
      pushScalar(kTKeyRotateX, v[0], false, v[0] != 0.0);
    } else if (entry.unit == PEACH_TRANSFORM_ROTATE_Y) {
      pushScalar(kTKeyRotateY, v[0], false, v[0] != 0.0);
    } else if (entry.unit == PEACH_TRANSFORM_ROTATE_Z) {
      pushScalar(kTKeyRotateZ, v[0], false, v[0] != 0.0);
    } else if (entry.unit == PEACH_TRANSFORM_PERSPECTIVE) {
      const double distance = v[1] == 1.0 ? (v[0] != 0.0 ? -1.0 / v[0] : 0.0) : v[0];
      pushScalar(kTKeyPerspective, distance, false, true);
    } else if (entry.unit == PEACH_TRANSFORM_SKEW_X) {
      pushScalar(kTKeySkewX, v[0], false, v[0] != 0.0);
    } else if (entry.unit == PEACH_TRANSFORM_SKEW_Y) {
      pushScalar(kTKeySkewY, v[0], false, v[0] != 0.0);
    } else if (entry.unit == PEACH_TRANSFORM_TRANSLATE_X_PERCENT) {
      pushScalar(kTKeyTranslateX, v[0], true, false);
    } else if (entry.unit == PEACH_TRANSFORM_TRANSLATE_Y_PERCENT) {
      pushScalar(kTKeyTranslateY, v[0], true, false);
    }
  }
  rec.authoredLength = entryIdx;
  rec.sources = (rec.sources & ~1u) | (entryIdx > 0 ? 1u : 0u);
  rec.sampledSources &= ~1u;
  finalizeTransform(rec);
  rec.oneEntries.assign(entries, entries + count);
  if (!rec.oneOwned && &rec != &g_scratch) ++g_oneOwnedCount;
  rec.oneOwned = true;
}

void setOneTransformOrigin(int slot, const peach_style_entry& entry) {
  TransformRecord& rec = recordForWrite(slot);
  if (entry.unit == PEACH_STYLE_UNSET) {
    resetOriginPart(rec);
    rec.sources &= ~2u;
    rec.sampledSources &= ~2u;
    return;
  }
  rec.hasOrigin = true;
  if (entry.unit == 3) {
    rec.originZ = entry.value[0];
    rec.sources |= 2u;
    return;
  }
  const int modeX = entry.value[2] != 0.0 ? static_cast<int>(entry.value[2]) : (entry.unit == 2 ? 2 : 1);
  const int modeY = entry.value[3] != 0.0 ? static_cast<int>(entry.value[3]) : (entry.unit == 2 ? 2 : 1);
  rec.originX = {modeX == 2 ? kAxisPercent : kAxisAbsolute, entry.value[0]};
  rec.originY = {modeY == 2 ? kAxisPercent : kAxisAbsolute, entry.value[1]};
  rec.originZ = 0.0;
  computeSceneOrigin(rec.originX, rec.sceneOriginModeX, rec.sceneOriginValueX);
  computeSceneOrigin(rec.originY, rec.sceneOriginModeY, rec.sceneOriginValueY);
  rec.sources |= 2u;
  rec.sampledSources &= ~2u;
}

namespace {
std::vector<peach_style_entry> oneTransformEntries(const TransformRecord& rec) {
  if (!rec.oneOwned) return {};
  const uint32_t origin = field("transformOrigin");
  std::vector<peach_style_entry> out;
  if (rec.hasOrigin && rec.originX.kind != kAxisCenter)
    out.push_back({origin, 1, {rec.originX.value, rec.originY.value,
                               rec.originX.kind == kAxisPercent ? 2.0 : 1.0,
                               rec.originY.kind == kAxisPercent ? 2.0 : 1.0}});
  if (rec.originZ != 0.0) out.push_back({origin, 3, {rec.originZ, 0, 0, 0}});
  if (out.empty()) out.push_back({origin, PEACH_STYLE_UNSET, {}});
  out.insert(out.end(), rec.oneEntries.begin(), rec.oneEntries.end());
  return out;
}
}  // namespace

std::vector<peach_style_entry> oneTransformRecord(int slot) {
  return oneTransformEntries(recordForRead(slot));
}

std::vector<peach_style_entry> authoredOneTransformRecord(int slot) {
  const auto& rec = recordForRead(slot);
  return oneTransformEntries(rec.presentedOver ? *rec.presentedOver : rec);
}

bool hasAnyOneTransform() { return g_oneOwnedCount != 0; }

void adoptOneTransformRecord(int slot, const peach_style_entry* entries, size_t count) {
  const uint32_t origin = field("transformOrigin");
  setOneTransformOrigin(slot, {origin, PEACH_STYLE_UNSET, {}});
  size_t at = 0;
  for (; at < count && entries[at].field == origin; ++at)
    if (entries[at].unit != PEACH_STYLE_UNSET) setOneTransformOrigin(slot, entries[at]);
  setOneTransform(slot, entries + at, count - at);
}

void presentOneTransform(int slot, std::span<const peach_style_entry> over) {
  auto own = recordForRead(slot).presentedOver;
  if (!own) own = std::make_shared<const TransformRecord>(recordForRead(slot));
  auto entries = oneTransformEntries(*own);
  if (entries.empty()) entries.push_back({field("transformOrigin"), PEACH_STYLE_UNSET, {}});
  for (const auto& entry : over) {
    const auto at = std::ranges::find_if(entries, [&](const auto& held) {
      return held.field == entry.field && held.unit == entry.unit;
    });
    if (at == entries.end()) entries.push_back(entry);
    else at->value[0] = entry.value[0];
  }
  adoptOneTransformRecord(slot, entries.data(), entries.size());
  recordForWrite(slot).presentedOver = std::move(own);
}

void restoreOneTransform(int slot) {
  const auto own = recordForRead(slot).presentedOver;
  if (!own) return;
  auto& rec = recordForWrite(slot);
  resetTransformPart(rec);
  rec = *own;
  if (rec.oneOwned && &rec != &g_scratch) ++g_oneOwnedCount;
}

bool oneTransformRecordValid(const peach_style_entry* entries, size_t count) {
  const uint32_t origin = field("transformOrigin");
  const uint32_t transform = field("transform");
  return count > 0 && entries[0].field == origin &&
      std::all_of(entries, entries + count, [&](const peach_style_entry& entry) {
        return (entry.field == origin || entry.field == transform) &&
            std::all_of(std::begin(entry.value), std::end(entry.value),
                        [](double value) { return std::isfinite(value); });
      });
}

void setResolvedTransform(int slot, const double* matrix) {
  auto& rec = recordForWrite(slot);
  if (!rec.resolvedMatrix) {
    resetTransformPart(rec);
    resetOriginPart(rec);
    rec.authoredLength = 1;
    rec.ops.emplace_back();
    auto& op = rec.ops.front();
    op.keyKind = kTKeyMatrix;
    op.rawNonTranslate = true;
    op.sceneValKind = kTValMatrixValid;
    op.matrixLen = 16;
    finalizeTransform(rec);
    rec.hasOrigin = true;
    rec.originX = rec.originY = {kAxisAbsolute, 0};
    computeSceneOrigin(rec.originX, rec.sceneOriginModeX, rec.sceneOriginValueX);
    computeSceneOrigin(rec.originY, rec.sceneOriginModeY, rec.sceneOriginValueY);
    rec.resolvedMatrix = true;
  }
  auto& op = rec.ops.front();
  std::copy_n(matrix, 16, op.matrixVals);
  op.matrixValid = std::all_of(matrix, matrix + 16, [](double value) { return std::isfinite(value); });
}

void setFlexTransform(int slot, const std::array<double, 4>& pose) {
  if (pose == std::array<double, 4>{1, 1, 0, 0}) flexTransforms.erase(slot);
  else {
    markStyleRecordSlot(slot, kStyleFamilyTransform);
    flexTransforms.insert_or_assign(slot, pose);
  }
}

bool hasAnyFlexTransform() { return !flexTransforms.empty(); }

std::optional<std::array<double, 4>> flexTransform(int slot) {
  if (flexTransforms.empty()) return std::nullopt;
  const auto found = flexTransforms.find(slot);
  if (found == flexTransforms.end()) return std::nullopt;
  return found->second;
}

bool transformActive(int slot) {
  return recordForRead(slot).hasActiveTransform || hasFlexTransform(slot);
}
bool transformTextActive(std::string_view text) {
  TransformRecord record;
  parseTransformCssString(record, text);
  return record.authoredLength > 0;
}
bool transformNeedsFrameObserver(int slot, bool live) {
  const auto& record = recordForRead(slot);
  return record.authoredLength > 0 && (live || !record.listBounded);
}
bool transformHasNonTranslate(int slot) { return recordForRead(slot).hasNonTranslate; }
void transformFiniteTranslate(int slot, double& x, double& y) {
  const auto& rec = recordForRead(slot);
  x = rec.sceneTx;
  y = rec.sceneTy;
}
bool transformMayLeavePlane(int slot) {
  for (const auto& op : recordForRead(slot).ops) {
    if (op.keyKind == kTKeyPerspective || op.keyKind == kTKeyRotateX ||
        op.keyKind == kTKeyRotateY) return true;
    if (op.keyKind == kTKeyMatrix) {
      if (!op.matrixValid || op.matrixLen == 6) continue;
      if (op.matrixLen == 16) {
        const auto& m = op.matrixVals;
        if (m[2] != 0 || m[3] != 0 || m[6] != 0 || m[7] != 0 ||
            m[8] != 0 || m[9] != 0 || m[10] != 1 || m[11] != 0 ||
            m[14] != 0 || m[15] != 1) return true;
        continue;
      }
      return true;
    }
  }
  return false;
}

bool transformSamplesTextBacking(int slot, bool swift) {
  if (swift && hasFlexTransform(slot)) return true;
  const auto& ops = recordForRead(slot).ops;
  for (const auto& op : ops) {
    if (swift && isScaleKey(op.keyKind) &&
        (op.sceneValKind != kTValNumber || op.num != 1)) return true;
    if (op.keyKind != kTKeyRotate && op.keyKind != kTKeyRotateZ) continue;
    if (op.keyKind == kTKeyRotate && op.rawNullish) continue;
    if (op.keyKind == kTKeyRotateZ && std::any_of(ops.begin(), ops.end(),
        [&](const auto& other) { return other.entryIndex == op.entryIndex &&
            other.keyKind == kTKeyRotate && !other.rawNullish; })) continue;
    if ((op.sceneValKind == kTValNumber || op.sceneValKind == kTValString) &&
        std::isfinite(op.num) && op.num != 0) return true;
  }
  return false;
}

}  // namespace peach_style_store

extern "C" int peach_transform_input_state(int slot) {
  const auto& input = peach_style_store::recordForRead(slot);
  return input.sources;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_transform_read(int slot) {
  using namespace peach_style_store;
  const auto& rec = recordForRead(slot);
  double* out = outputBuffer();
  out[kTReadAuthoredLength] = static_cast<double>(rec.authoredLength);
  out[kTReadHasActive] = transformActive(slot) ? 1.0 : 0.0;
  out[kTReadHasNonTranslate] = rec.hasNonTranslate ? 1.0 : 0.0;
  out[kTReadListBounded] = rec.listBounded ? 1.0 : 0.0;
  out[kTReadSceneUnbounded] = rec.sceneUnbounded ? 1.0 : 0.0;
  out[kTReadSceneOpCount] = static_cast<double>(rec.sceneOpCount);
  out[kTReadSceneTx] = rec.sceneTx;
  out[kTReadSceneTy] = rec.sceneTy;
  out[kTReadHasOrigin] = rec.hasOrigin ? 1.0 : 0.0;
  out[kTReadKeyOpCount] = static_cast<double>(rec.ops.size());
  out[kTReadHasNonTranslateEntry] = rec.hasNonTranslateEntry ? 1.0 : 0.0;
}

extern "C" void peach_transform_translate(
    int slot, double width, double height) {
  using namespace peach_style_store;
  const auto& rec = recordForRead(slot);
  double* out = outputBuffer();
  double x = 0.0;
  double y = 0.0;
  for (const auto& op : rec.ops) {
    if (op.keyKind == kTKeyMatrix && op.matrixValid) {
      const int origin = op.matrixLen == 16 ? 12 : 4;
      x += op.matrixVals[origin];
      y += op.matrixVals[origin + 1];
    } else if (op.keyKind == kTKeyTranslateX) {
      if (op.isPercent && std::isfinite(op.num)) {
        const double v = (op.num / 100.0) * width;
        if (std::isfinite(v)) x += v;
      } else if ((op.sceneValKind == kTValNumber || op.sceneValKind == kTValString) &&
                 std::isfinite(op.num)) {
        x += op.num;
      }
    } else if (op.keyKind == kTKeyTranslateY) {
      if (op.isPercent && std::isfinite(op.num)) {
        const double v = (op.num / 100.0) * height;
        if (std::isfinite(v)) y += v;
      } else if ((op.sceneValKind == kTValNumber || op.sceneValKind == kTValString) &&
                 std::isfinite(op.num)) {
        y += op.num;
      }
    }
  }
  out[0] = x;
  out[1] = y;
}

bool peach_style_store::transformZeroAngle(uint32_t field, double value) {
  return value == 0 && isRotateOrSkewKey(classifyKey(field));
}

bool peach_style_store::transformZeroAngle(uint32_t field, std::string_view value) {
  if (value.size() > kStyleTextCapacity || !isRotateOrSkewKey(classifyKey(field))) return false;
  bool ok = false;
  const double angle = parseJsFloatPrefix(value, &ok);
  return ok && angle == 0;
}

void peach_style_store::transformResolvedOrigin(int slot, double width, double height, double out[3]) {
  const auto& rec = recordForRead(slot);
  out[0] = resolveAxis(rec.originX, width);
  out[1] = resolveAxis(rec.originY, height);
  out[2] = rec.originZ;
}

extern "C" void peach_transform_read_origin(
    int slot, double width, double height) {
  peach_style_store::transformResolvedOrigin(slot, width, height, peach_style_store::outputBuffer());
}

bool peach_style_store::transformGeometrySizes(int slot) {
  if (hasFlexTransform(slot)) return true;
  for (const auto& op : recordForRead(slot).ops) {
    if (op.keyKind < 3 || op.keyKind > kTKeyMatrix) continue;
    if (op.keyKind == kTKeyMatrix) return true;
    if (op.sceneValKind != kTValNumber && !op.isPercent && op.sceneValKind != kTValString) continue;
    if (op.keyKind <= 5 && op.sceneValKind == kTValNumber && op.num == 1) continue;
    return true;
  }
  return false;
}

extern "C" int peach_transform_geometry_sizes(int slot) {
  return peach_style_store::transformGeometrySizes(slot);
}

// each normalized op carries
// [0] entryIndex, [1] keyKind, [2] valueKind (0=invalid, 1=number, 2=percent, 3=string, 4=matrix),
// [3] num, [4] endsWithRad, [5] matrixLen, [6..21] matrixVals
enum class NormalizedValueKind { invalid, number, percent, angle, matrix };

static NormalizedValueKind normalizedValueKind(const peach_style_store::TransformOp& op) {
  using namespace peach_style_store;
  if (op.keyKind == kTKeyMatrix) return NormalizedValueKind::matrix;
  if (op.sceneValKind == kTValNumber) return NormalizedValueKind::number;
  if (op.isPercent) return NormalizedValueKind::percent;
  if (op.sceneValKind == kTValString) return NormalizedValueKind::angle;
  return NormalizedValueKind::invalid;
}

static void writeNormalizedTransformOp(const peach_style_store::TransformOp& op, double* out) {
  using namespace peach_style_store;
  const auto kind = normalizedValueKind(op);
  out[0] = static_cast<double>(op.entryIndex);
  out[1] = static_cast<double>(op.keyKind);
  out[2] = static_cast<double>(kind);
  out[4] = kind == NormalizedValueKind::angle && op.endsWithRad ? 1.0 : 0.0;
  out[5] = 0.0;
  if (kind == NormalizedValueKind::matrix) {
    out[3] = 0.0;
    out[5] = op.matrixValid ? static_cast<double>(op.matrixLen) : 0.0;
    for (int i = 0; i < op.matrixLen; ++i) out[6 + i] = op.matrixVals[i];
  } else out[3] = kind == NormalizedValueKind::invalid ? kNaN : op.num;
}

bool peach_style_store::readNormalizedTransformOp(int slot, size_t index, double* out) {
  const auto& ops = recordForRead(slot).ops;
  if (index >= ops.size()) return false;
  writeNormalizedTransformOp(ops[index], out);
  return true;
}

std::span<const double> peach_style_store::normalizedTransformRecord(int slot) {
  using namespace peach_style_store;
  // each entry has a field count followed by key, kind and value words; a
  // matrix's value is its length, followed by that many doubles
  static std::vector<double> result;
  const auto& ops = recordForRead(slot).ops;
  const size_t capacity = 1 + ops.size() * 20;
  if (result.size() < capacity) result.resize(capacity);
  result[0] = 0;
  double* out = result.data() + 1;
  double* fieldCount = nullptr;
  int previous = -1;
  for (const auto& op : ops) {
    const auto kind = normalizedValueKind(op);
    if (kind == NormalizedValueKind::invalid || op.keyKind <= kTKeyEmpty || op.keyKind > kTKeyMatrix) continue;
    if (op.entryIndex != previous) {
      ++result[0];
      previous = op.entryIndex;
      fieldCount = out++;
      *fieldCount = 0;
    }
    ++*fieldCount;
    *out++ = op.keyKind;
    if (kind == NormalizedValueKind::matrix) {
      const int count = op.matrixValid ? op.matrixLen : 0;
      *out++ = 5;
      *out++ = count;
      out = std::copy_n(op.matrixVals, count, out);
    } else {
      *out++ = static_cast<int>(kind) + (kind == NormalizedValueKind::angle && op.endsWithRad);
      *out++ = op.num;
    }
  }
  return {result.data(), static_cast<size_t>(out - result.data())};
}

uintptr_t peach_style_store::normalizedTransformEntries(int slot) {
  return reinterpret_cast<uintptr_t>(normalizedTransformRecord(slot).data());
}

void peach_style_store::resolveTransform(
    int slot, double x, double y, double width, double height, double* out) {
  resolveNodeTransform(slot, slot, x, y, width, height, out);
}

void peach_style_store::resolveNodeTransform(
    int slot, int styleSlot, double x, double y, double width, double height, double* out) {
  using namespace peach_style_store;
  const auto& rec = recordForRead(styleSlot);
  const auto flex = flexTransforms.empty() ? flexTransforms.end() : flexTransforms.find(slot);
  if (!rec.hasActiveTransform && flex == flexTransforms.end()) {
    out[kTResValid] = 0.0;
    return;
  }
  const double ox = x + resolveAxis(rec.originX, width);
  const double oy = y + resolveAxis(rec.originY, height);
  const double oz = rec.originZ;
  if (!std::isfinite(ox) || !std::isfinite(oy) || !std::isfinite(oz)) {
    out[kTResValid] = 0.0;
    return;
  }

  double matrix[16]{
      1.0, 0.0, 0.0, ox,
      0.0, 1.0, 0.0, oy,
      0.0, 0.0, 1.0, oz,
      0.0, 0.0, 0.0, 1.0,
  };
  double product[16]{};
  bool hasPercentTranslate = false;
  double percentTx = 0.0;
  double percentTy = 0.0;

  for (const auto& op : rec.ops) {
    if (op.keyKind == kTKeyTranslateX || op.keyKind == kTKeyTranslateY) {
      if (op.isPercent) {
        hasPercentTranslate = true;
        const double tv = std::isfinite(op.num)
                              ? (op.num * (op.keyKind == kTKeyTranslateX ? width : height)) / 100.0
                              : kNaN;
        if (std::isfinite(tv)) {
          if (op.keyKind == kTKeyTranslateX) percentTx += tv;
          else percentTy += tv;
        }
      } else if (op.sceneValKind == kTValNumber && std::isfinite(op.num)) {
        if (op.keyKind == kTKeyTranslateX) percentTx += op.num;
        else percentTy += op.num;
      }
    }

    double opMat[16]{
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    };
    if (op.keyKind == kTKeyMatrix) {
      if (!op.matrixValid) continue;
      if (op.matrixLen == 16) {
        for (int row = 0; row < 4; ++row) {
          for (int col = 0; col < 4; ++col) {
            opMat[row * 4 + col] = op.matrixVals[col * 4 + row];
          }
        }
      } else if (op.matrixLen == 6) {
        opMat[0] = op.matrixVals[0];
        opMat[1] = op.matrixVals[2];
        opMat[3] = op.matrixVals[4];
        opMat[4] = op.matrixVals[1];
        opMat[5] = op.matrixVals[3];
        opMat[7] = op.matrixVals[5];
      } else {
        continue;
      }
      // snap float/double trig residue (e.g. sin(pi)) so 180-degree flips stay axis-aligned
      if (std::abs(opMat[1]) < 1e-6) opMat[1] = 0.0;
      if (std::abs(opMat[4]) < 1e-6) opMat[4] = 0.0;
    } else {
      if (!op.hasNumericVal) continue;
      double value = op.num;
      if (isRotateOrSkewKey(op.keyKind) && op.isStringAngle && !op.endsWithRad) {
        value *= (kPi / 180.0);
      }
      switch (op.keyKind) {
        case kTKeyTranslateX:
          opMat[3] = op.isPercent ? (value * width) / 100.0 : value;
          break;
        case kTKeyTranslateY:
          opMat[7] = op.isPercent ? (value * height) / 100.0 : value;
          break;
        case kTKeyScale:
          opMat[0] = opMat[5] = opMat[10] = value;
          break;
        case kTKeyScaleX:
          opMat[0] = value;
          break;
        case kTKeyScaleY:
          opMat[5] = value;
          break;
        case kTKeyPerspective: {
          if (op.isPercent) hasPercentTranslate = true;
          const double distance = op.isPercent ? (value * std::max(width, height)) / 100.0 : value;
          if (distance == 0.0 || !std::isfinite(distance)) continue;
          opMat[14] = -1.0 / distance;
          break;
        }
        case kTKeyRotateX: {
          const double c = snappedCos(value);
          const double s = snappedSin(value);
          opMat[5] = opMat[10] = c;
          opMat[6] = -s;
          opMat[9] = s;
          break;
        }
        case kTKeyRotateY: {
          const double c = snappedCos(value);
          const double s = snappedSin(value);
          opMat[0] = opMat[10] = c;
          opMat[2] = s;
          opMat[8] = -s;
          break;
        }
        case kTKeyRotate:
        case kTKeyRotateZ: {
          const double c = snappedCos(value);
          const double s = snappedSin(value);
          opMat[0] = opMat[5] = c;
          opMat[1] = -s;
          opMat[4] = s;
          break;
        }
        case kTKeySkewX:
          opMat[1] = std::tan(value);
          break;
        case kTKeySkewY:
          opMat[4] = std::tan(value);
          break;
        default:
          continue;
      }
    }

    for (int row = 0; row < 4; ++row) {
      for (int col = 0; col < 4; ++col) {
        const int idx = row * 4;
        product[idx + col] =
            matrix[idx] * opMat[col] +
            matrix[idx + 1] * opMat[4 + col] +
            matrix[idx + 2] * opMat[8 + col] +
            matrix[idx + 3] * opMat[12 + col];
      }
    }
    std::memcpy(matrix, product, sizeof(matrix));
  }

  if (flex != flexTransforms.end()) {
    const auto [sx, sy, tx, ty] = flex->second;
    for (int row = 0; row < 16; row += 4) {
      matrix[row + 3] += matrix[row] * tx + matrix[row + 1] * ty;
      matrix[row] *= sx;
      matrix[row + 1] *= sy;
    }
  }
  const double det = peach_scene::determinant4(matrix);
  const bool planar =
      (matrix[8] == 0.0 && matrix[9] == 0.0 && matrix[12] == 0.0 && matrix[13] == 0.0);
  const double m[9]{
      matrix[0],
      matrix[1],
      matrix[3] - matrix[0] * ox - matrix[1] * oy - matrix[2] * oz,
      matrix[4],
      matrix[5],
      matrix[7] - matrix[4] * ox - matrix[5] * oy - matrix[6] * oz,
      matrix[12],
      matrix[13],
      matrix[15] - matrix[12] * ox - matrix[13] * oy - matrix[14] * oz,
  };
  out[kTResValid] = 1.0;
  for (int i = 0; i < 9; ++i) out[kTResMatrix + i] = m[i];
  out[kTResDeterminant] = det;
  out[kTResPlanar] = planar ? 1.0 : 0.0;
  out[kTResFacesAway] = peach_scene::transformPlaneFacesAway(m, det) ? 1.0 : 0.0;
  out[kTResHasPercentTranslate] = hasPercentTranslate ? 1.0 : 0.0;
  out[kTResPercentTx] = percentTx;
  out[kTResPercentTy] = percentTy;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_transform_resolve(
    int slot, double x, double y, double width, double height) {
  peach_style_store::resolveTransform(slot, x, y, width, height, peach_style_store::outputBuffer());
}

namespace peach_paint {
void composeStyleRecord(int slot, double* record);
}

static void fillSceneRecordImpl(int slot, bool zeroTail) {
  using namespace peach_style_store;
  const auto& rec = recordForRead(slot);
  double* r = reinterpret_cast<double*>(peach_style_record());
  if (r[kRecordCompose] != 0) {
    peach_paint::composeStyleRecord(slot, r);
    r[kRecordCompose] = 0;
  }
  int flags = static_cast<int>(r[kRecordStyleFlags]);
  if (rec.authoredLength > 0) {
    flags |= peach_scene::kTransformStyle | peach_scene::kExtentTransform | peach_scene::kLiveExtentStyle;
  } else {
    flags &= ~(peach_scene::kTransformStyle | peach_scene::kExtentTransform);
  }
  // the bounded ops describe the authored style alone. controller poses also
  // need the full matrix when a style or box is reapplied during a glide.
  if (rec.sceneUnbounded || hasFlexTransform(slot)) {
    flags |= peach_scene::kTransformUnbounded;
  } else {
    flags &= ~peach_scene::kTransformUnbounded;
  }
  if (rec.presentationLayer) {
    flags |= peach_scene::kPresentationLayerTransform;
  }
  r[kRecordStyleFlags] = static_cast<double>(flags);
  r[kRecordTranslateX] = rec.sceneTx;
  r[kRecordTranslateY] = rec.sceneTy;
  r[kRecordOpCount] = static_cast<double>(rec.sceneOpCount);
  r[kRecordTransformLength] = static_cast<double>(rec.authoredLength);
  for (int i = 0; i < rec.sceneOpCount; ++i) {
    const int ob = kRecordOps + i * peach_scene::kTransformOpStride;
    r[ob + 0] = rec.sceneOps[i].kind;
    r[ob + 1] = rec.sceneOps[i].a;
    r[ob + 2] = rec.sceneOps[i].b;
    r[ob + 3] = rec.sceneOps[i].c;
  }
  if (zeroTail) {
    for (int i = rec.sceneOpCount; i < peach_scene::kMaxTransformOps; ++i) {
      const int ob = kRecordOps + i * peach_scene::kTransformOpStride;
      r[ob + 0] = 0.0;
      r[ob + 1] = 0.0;
      r[ob + 2] = 0.0;
      r[ob + 3] = 0.0;
    }
  }
  r[kRecordOriginModeX] = static_cast<double>(rec.sceneOriginModeX);
  r[kRecordOriginX] = rec.sceneOriginValueX;
  r[kRecordOriginModeY] = static_cast<double>(rec.sceneOriginModeY);
  r[kRecordOriginY] = rec.sceneOriginValueY;
}

extern "C" void peach_transform_fill_scene_record(int slot) {
  fillSceneRecordImpl(slot, true);
}

extern "C" void peach_transform_fill_scene_record_no_tail(int slot) {
  fillSceneRecordImpl(slot, false);
}
