#pragma once

// the media hosts as container records (container_record.h), written in this
// order by core-abi/ios/native-one-hosts.tsx and, for a DOM video element,
// packages/one-runtime/src/core/web/dom-video.ts

#include "container_record.h"

#include <optional>
#include <string>
#include <vector>

namespace peach_container {

struct PictureInPicture {
  bool active = false, autoEnter = false;
  bool operator==(const PictureInPicture&) const = default;
};

inline std::optional<PictureInPicture> readPictureInPicture(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kPictureInPicture) return std::nullopt;
  auto& in = *opened;
  PictureInPicture out;
  out.active = in.flag();
  out.autoEnter = in.flag();
  if (!in.ok()) return std::nullopt;
  return out;
}

// One's camera (OneNativeCameraView); the device keeps its last activity when
// active is absent
struct Camera {
  std::optional<bool> active;
  std::optional<std::string> facing, flash;
  std::vector<std::string> codeTypes;
  bool enableTorch = false;
  double zoom = 0, fps = 0;
  std::optional<std::string> zoomValue, stabilization;
  bool hdr = false;
  // a frame processor's channel (core-abi/native/PeachFrames.h), 0 for none
  uint32_t frameChannel = 0;
  bool operator==(const Camera&) const = default;
};

inline std::optional<Camera> readCamera(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kCamera) return std::nullopt;
  auto& in = *opened;
  Camera out;
  out.active = in.optionalFlag();
  if (const auto value = in.string()) out.facing = std::string(*value);
  const uint32_t count = in.count();
  for (uint32_t index = 0; index < count && in.ok(); ++index) out.codeTypes.emplace_back(in.stringOr(""));
  if (const auto value = in.string()) out.flash = std::string(*value);
  out.enableTorch = in.flag();
  out.zoom = in.optionalNumber().value_or(0);
  if (const auto id = in.string()) out.zoomValue = std::string(*id);
  out.fps = in.optionalNumber().value_or(0);
  out.hdr = in.flag();
  if (const auto mode = in.string()) out.stabilization = std::string(*mode);
  out.frameChannel = static_cast<uint32_t>(in.optionalNumber().value_or(0));
  if (!in.ok()) return std::nullopt;
  return out;
}

struct Video {
  std::optional<std::string> src;
  bool muted = false, loop = false, playsInline = false, controls = false;
  bool operator==(const Video&) const = default;
};

inline std::optional<Video> readVideo(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kVideo) return std::nullopt;
  auto& in = *opened;
  Video out;
  if (const auto value = in.string()) out.src = std::string(*value);
  out.muted = in.flag();
  out.loop = in.flag();
  out.playsInline = in.flag();
  out.controls = in.flag();
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container
