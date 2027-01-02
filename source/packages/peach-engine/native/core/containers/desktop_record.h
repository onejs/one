#pragma once

#include "container_record.h"

#include <vector>

namespace peach_container {

// packages/one-runtime/src/core/ios/dom-presentation.ts
struct DesktopPresentation {
  uint64_t content, source;
  bool popover, sheet, open;
  uint32_t revision, acknowledged;
  double width, height;
  bool manual;
};

inline std::optional<DesktopPresentation> readDesktopPresentation(Reader& reader) {
  if (reader.kind() != kDesktopPresentation) return std::nullopt;
  const double content = reader.number(), source = reader.number();
  const bool popover = reader.flag(), sheet = reader.flag(), open = reader.flag();
  const double revision = reader.number(), acknowledged = reader.number();
  const double width = reader.optionalNumber().value_or(0);
  const double height = reader.optionalNumber().value_or(0);
  const bool manual = reader.flag();
  constexpr double maxHandle = 0x1fffffffffffff;
  constexpr double maxEvent = UINT32_MAX;
  if (!reader.ok() || !(content > 0 && content <= maxHandle) ||
      !(source >= 0 && source <= maxHandle) || !(revision >= 0 && revision <= maxEvent) ||
      !(acknowledged >= 0 && acknowledged <= maxEvent)) return std::nullopt;
  return DesktopPresentation{uint64_t(content), uint64_t(source), popover, sheet, open,
                             uint32_t(revision), uint32_t(acknowledged), width, height, manual};
}

// packages/one-runtime/src/core/native/dom-input.ts
struct DomSelect {
  struct Option {
    std::string_view key, label;
    bool disabled;
  };
  bool mounted, disabled;
  std::string_view selection, label;
  double acknowledged;
  std::vector<Option> options;
};

inline std::optional<DomSelect> readDomSelect(Reader& reader) {
  if (reader.kind() != kDomSelect) return std::nullopt;
  DomSelect field{};
  field.mounted = reader.flag();
  if (field.mounted) {
    field.selection = reader.stringOr("");
    field.label = reader.stringOr("");
    field.disabled = reader.flag();
    field.acknowledged = reader.number();
    const auto count = reader.count();
    for (uint32_t index = 0; index < count && reader.ok(); ++index) {
      const auto key = reader.stringOr(""), label = reader.stringOr("");
      field.options.push_back({key, label, reader.flag()});
    }
  }
  return reader.ok() ? std::optional(std::move(field)) : std::nullopt;
}

struct DomCheckable {
  bool mounted, radio, checked, disabled;
  Color tint;
  std::string_view label, hint;
};

inline std::optional<DomCheckable> readDomCheckable(Reader& reader) {
  if (reader.kind() != kDomCheckable) return std::nullopt;
  DomCheckable field{};
  field.mounted = reader.flag();
  if (field.mounted) {
    field.radio = reader.flag();
    field.checked = reader.flag();
    field.disabled = reader.flag();
    field.tint = reader.color();
    field.label = reader.stringOr("");
    field.hint = reader.stringOr("");
  }
  if (!reader.ok()) return std::nullopt;
  return field;
}

// packages/one-runtime/src/core/native/iframe-container.ts
struct IFrame {
  std::string_view html, title;
};

inline std::optional<IFrame> readIFrame(Reader& reader) {
  if (reader.kind() != kIFrame) return std::nullopt;
  const auto html = reader.string(), title = reader.string();
  if (!reader.ok() || !html || !title) return std::nullopt;
  return IFrame{*html, *title};
}

}  // namespace peach_container
