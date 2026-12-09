#pragma once

// One's view effects as container records (container_record.h), written by
// core-abi/ios/native-effects.tsx in this order: a mask names its mask child (the node whose alpha masks it), a
// blur its tint and intensity, an edge fade its four edges, radius, whether it
// paints an overlay and the four overlay colors

#include "container_record.h"

#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>

namespace peach_container {

struct Blur {
  std::string tint = "default";
  double intensity = 0.5;
  bool operator==(const Blur&) const = default;
};

// top, bottom, left, right
struct EdgeFade {
  std::array<double, 4> fades{};
  std::array<std::string, 4> curves{"smooth", "smooth", "smooth", "smooth"};
  double fadeRadius = 0;
  bool overlay = false;
  std::array<uint32_t, 4> colors{};
  bool operator==(const EdgeFade&) const = default;
};

inline std::optional<uint64_t> readMask(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kMask) return std::nullopt;
  const auto text = opened->stringOr("");
  uint64_t node = 0;
  const auto parsed = std::from_chars(text.data(), text.data() + text.size(), node);
  if (!opened->ok() || parsed.ec != std::errc() || parsed.ptr != text.data() + text.size() || !node)
    return std::nullopt;
  return node;
}
inline std::optional<Blur> readBlur(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kBlur) return std::nullopt;
  auto& in = *opened;
  Blur out;
  out.tint = std::string(in.stringOr("default"));
  out.intensity = in.number();
  if (!in.ok()) return std::nullopt;
  return out;
}

inline std::optional<EdgeFade> readEdgeFade(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kEdgeFade) return std::nullopt;
  auto& in = *opened;
  EdgeFade out;
  for (auto& fade : out.fades) fade = in.optionalNumber().value_or(0);
  for (auto& curve : out.curves) curve = std::string(in.stringOr("smooth"));
  out.fadeRadius = in.optionalNumber().value_or(0);
  out.overlay = in.flag();
  for (auto& color : out.colors) color = in.color().argb;
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container
