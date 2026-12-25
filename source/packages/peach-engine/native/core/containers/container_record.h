#pragma once

// a native container's configuration (a stack, a tab bar, a presentation) as a
// control record (uikit_commit.h Control): a kind and a field count, the f64
// fields, then a utf-8 tail. a container's host writes its fields in the order
// its reader here reads them (packages/one-runtime/src/ios/container-record.ts); a string is a
// field holding its byte length in the tail, or -1 when absent

#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace peach_container {

enum Kind : uint32_t {
  kTabs = 0x200,
  kSplitView = 0x201,
  kContextMenu = 0x202,
  kNativeMenu = 0x203,
  kNativeSheet = 0x204,
  kToolbarEntry = 0x205,
  kDesktopPresentation = 0x206,
  kIFrame = 0x207,
  kAndroidMenuTrigger = 0x208,
  kAndroidProgressBar = 0x209,
  kAndroidRefresh = 0x20a,
  kAndroidKeyboardGestureArea = 0x20b,
  kAndroidVideo = 0x20c,
  kAndroidWebView = 0x20d,
  kAndroidDOMPresentation = 0x20e,
  kAndroidSheet = 0x20f,
  kAndroidSwipeRow = 0x210,
  // kind ranges: apple hosts 0x211-0x23f, generated SwiftUI controls
  // 0x240-0x24f, mac app kinds 0x250-0x25f, android and linux from 0x260
  kStack = 0x211,
  kSwipeActions = 0x212,
  kRefreshControl = 0x213,
  kScrollScope = 0x214,
  kKeyboardView = 0x216,
  kInputAccessory = 0x217,
  kPictureInPicture = 0x218,
  kTooltip = 0x219,
  kPager = 0x21a,
  kCamera = 0x21b,
  kMask = 0x21c,
  kBlur = 0x21d,
  kEdgeFade = 0x21e,
  kVideo = 0x21f,
  kZoomMarker = 0x220,
  kReservedRegions = 0x221,
  kDOMHost = 0x222,
  kTextControl = 0x223,
  kPopover = 0x224,
  kTableList = 0x225,
  kSwiftHost = 0x226,
  kSwiftUI = 0x240,
  kMacStack = 0x250,
  kMacSearchCommand = 0x251,
  kMacTabs = 0x252,
  kMacSplit = 0x253,
  kMacGlass = 0x254,
  kMacControl = 0x255,
  kMacTableList = 0x256,
  kMacAppKitView = 0x257,
  kAndroidTabs = 0x260,
  kAndroidKotlinSource = 0x261,
  kAndroidDateInput = 0x262,
  kAndroidSelect = 0x263,
  kAndroidToolbar = 0x264,
  kAndroidMenu = 0x265,
  kAndroidCompose = 0x266,
  kAndroidMap = 0x267,
  kAndroidRangeInput = 0x268,
  kAndroidCheckable = 0x269,
};

// a color as react native processes it: 0xAARRGGBB, or the names of a
// platform color to resolve in order
struct Color {
  enum class Type : uint8_t { none, argb, semantic };
  Type type = Type::none;
  uint32_t argb = 0;
  std::string names;  // space separated
  explicit operator bool() const { return type != Type::none; }
  bool operator==(const Color&) const = default;
};

// a bar item, menu or tab image: an sf symbol, a remote image at its scale,
// or an asset by name
struct BarImage {
  enum class Type : uint8_t { symbol, image, xcasset };
  Type type = Type::symbol;
  std::string name;  // a symbol, an image uri or an asset name
  double scale = 1;
  std::optional<std::string> renderingMode;
  bool operator==(const BarImage&) const = default;
};

class Reader {
 public:
  static std::optional<Reader> open(std::span<const uint8_t> bytes) {
    if (bytes.size() < 8) return std::nullopt;
    uint32_t kind = 0, count = 0;
    std::memcpy(&kind, bytes.data(), 4);
    std::memcpy(&count, bytes.data() + 4, 4);
    if ((bytes.size() - 8) / 8 < count) return std::nullopt;
    return Reader(kind, bytes.subspan(8, size_t(count) * 8),
                  {reinterpret_cast<const char*>(bytes.data()) + 8 + size_t(count) * 8,
                   bytes.size() - 8 - size_t(count) * 8});
  }

  uint32_t kind() const { return kind_; }
  // whether every field read lay inside the record and the tail
  bool ok() const { return ok_; }
  bool hasFields() const { return field_ * 8 < fields_.size(); }
  bool hasText() const { return offset_ < text_.size(); }

  double number() {
    if (field_ * 8 >= fields_.size()) {
      ok_ = false;
      return 0;
    }
    double value;
    std::memcpy(&value, fields_.data() + field_++ * 8, 8);
    return value;
  }
  std::optional<double> optionalNumber() {
    const double value = number();
    return std::isnan(value) ? std::nullopt : std::optional(value);
  }
  bool flag() { return number() != 0; }
  std::optional<bool> optionalFlag() {
    const auto value = optionalNumber();
    return value ? std::optional(*value != 0) : std::nullopt;
  }
  uint32_t count() {
    const double value = number();
    if (!(value >= 0) || value > 1e7) {
      ok_ = false;
      return 0;
    }
    return uint32_t(value);
  }
  std::optional<std::string_view> string() {
    const double length = number();
    if (length < 0) return std::nullopt;
    if (!(length <= double(text_.size() - offset_))) {
      ok_ = false;
      return std::nullopt;
    }
    const auto value = text_.substr(offset_, size_t(length));
    offset_ += size_t(length);
    return value;
  }
  std::string_view stringOr(std::string_view fallback) { return string().value_or(fallback); }
  // a final string can be read without walking the variable-length fields before it
  std::string_view lastString() const {
    if (!hasFields()) return {};
    const double length = Reader(kind_, fields_.last(8), {}).number();
    if (!(length > 0 && length <= double(text_.size() - offset_)) || length != size_t(length))
      return {};
    return text_.substr(text_.size() - size_t(length));
  }
  std::optional<BarImage> barImage() {
    const double type = number();
    if (std::isnan(type)) return std::nullopt;
    BarImage out;
    out.type = BarImage::Type(uint8_t(type));
    out.name = std::string(stringOr(""));
    out.scale = number();
    const auto mode = string();
    if (mode) out.renderingMode = std::string(*mode);
    return out;
  }
  Color color() {
    const double value = number();
    if (std::isnan(value)) return {};
    if (value == -2) return {Color::Type::semantic, 0, std::string(string().value_or(""))};
    return {Color::Type::argb, uint32_t(value), {}};
  }

 private:
  Reader(uint32_t kind, std::span<const uint8_t> fields, std::string_view text)
      : kind_(kind), fields_(fields), text_(text) {}

  uint32_t kind_;
  std::span<const uint8_t> fields_;
  std::string_view text_;
  size_t field_ = 0, offset_ = 0;
  bool ok_ = true;
};

// a record a native host writes for another native host, in Reader's layout
class Writer {
 public:
  explicit Writer(uint32_t kind) : kind_(kind) {}
  Writer& number(double value) {
    fields_.push_back(value);
    return *this;
  }
  Writer& flag(bool value) { return number(value ? 1 : 0); }
  Writer& optionalNumber(std::optional<double> value) { return number(value.value_or(NAN)); }
  Writer& optionalFlag(std::optional<bool> value) { return number(value ? (*value ? 1 : 0) : NAN); }
  Writer& string(std::optional<std::string_view> value) {
    if (!value) return number(-1);
    text_.append(*value);
    return number(double(value->size()));
  }
  std::vector<uint8_t> bytes() const {
    std::vector<uint8_t> out(8 + fields_.size() * 8 + text_.size());
    const uint32_t count = uint32_t(fields_.size());
    std::memcpy(out.data(), &kind_, 4);
    std::memcpy(out.data() + 4, &count, 4);
    if (!fields_.empty()) std::memcpy(out.data() + 8, fields_.data(), fields_.size() * 8);
    if (!text_.empty()) std::memcpy(out.data() + 8 + fields_.size() * 8, text_.data(), text_.size());
    return out;
  }

 private:
  uint32_t kind_;
  std::vector<double> fields_;
  std::string text_;
};

}  // namespace peach_container
