#pragma once

#include "../core/style/image_intrinsic_size.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <list>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// how large the loader asks a decode to be, and when a failed fetch may run
// again. sizes follow javascript number semantics: a nan input stays nan.
namespace peach_image {

inline std::array<double, 2> decode_scale_for(double width, double height, double requested_width, double requested_height) {
  const double wr = requested_width != 0 && !std::isnan(requested_width) ? requested_width / width : 0;
  const double hr = requested_height != 0 && !std::isnan(requested_height) ? requested_height / height : 0;
  const double scale = std::isnan(wr) || std::isnan(hr) ? NAN : std::max(wr, hr);
  if (!(scale > 0) || scale >= 1) return {};
  return {std::max(1.0, std::round(width * scale)), std::max(1.0, std::round(height * scale))};
}

struct DecodeSizing {
  double power_of_two = 0;
  double granular = 0;
  double clamps = 0;
  double invalid = 0;
};

struct DecodeRequest {
  std::string cache_key;
  std::optional<double> scale;
  std::optional<double> width;
  std::optional<double> height;
  std::optional<std::array<double, 2>> raster;
};

struct DecodePlan {
  int route;
  std::optional<double> width, height;
};
struct SvgRasterSource {
  std::optional<std::string> source;
  double width, height;
};

class ImageRequests {
 public:
  // the largest decode on one axis: the smallest max texture dimension the gl
  // and webgpu backends share. memory is the cache budget's job, not this one
  static constexpr double kDecodeMax = 4096;

  // 0 when the size cannot be decoded
  double decode_bucket(double size, double device_scale);
  // resize width and height, then raster target width and height; 0 is absent
  std::array<double, 4> decode_request(double width, double height, double request_scale,
                                       bool has_scale, double scale, bool resize_none,
                                       bool raster);
  DecodeRequest request(const std::string& uri, double width, double height,
                        double request_scale, std::optional<double> scale,
                        const std::string& mode, bool source_rect, bool raster);
  static std::optional<DecodeRequest> prefetch(const std::string& uri, const std::string& key);
  static bool svg_uri(const std::string& uri);
  static bool svg_bytes(const uint8_t* data, size_t size);
  static bool video_uri(const std::string& uri);
  static DecodePlan decode_plan(const std::string& uri, bool svg_bytes,
                               std::optional<double> width, std::optional<double> height,
                               std::optional<std::array<double, 2>> raster);
  static SvgRasterSource prepare_svg(const std::string& source, double width, double height,
                                     bool intrinsic);
  // an svg's own size, none for other bytes
  static std::optional<peach_style_store::ImageIntrinsicSize> svg_intrinsic_size(std::string_view source);
  const DecodeSizing& sizing() const { return sizing_; }

  static bool retryable(const std::string& message);
  // the delay before the source may fetch again
  double retry_schedule(const std::string& source, double now);
  // 0 not blocked, 1 blocked, 2 the block expired and was reset
  int retry_blocked(const std::string& source, double now);
  bool retry_pending(const std::string& source) const { return blocked_.count(source) > 0; }
  void retry_expire(const std::string& source) { blocked_.erase(source); }
  void retry_reset(const std::string& source);
  void retry_reset_all();
  // resets the uri and its header variants, returning the sources it reset
  std::vector<std::string> retry_reset_uri(const std::string& uri);

 private:
  std::unordered_map<std::string, double> blocked_;
  std::unordered_map<std::string, int> attempts_;
  DecodeSizing sizing_;
};

ImageRequests& image_requests();

class LiveFrames {
 public:
  enum Op { kPresent, kForward, kSkip, kAck, kClear, kActive, kCount, kAnimate, kHold, kMotions, kUnanimate };
  double apply(int op, const std::string& channel, double value);
  std::vector<std::string> hold(bool held);
  std::vector<std::string> motions() const;
  size_t channel_epoch() const { return channel_epoch_; }
  size_t active() const { return active_.size(); }
  bool active(const std::string& channel) const { return active_index_.count(channel) != 0; }
  double publishes() const { return publishes_; }
  double skips() const { return skips_; }
  double heals() const { return heals_; }

 private:
  struct Channel {
    std::deque<double> in_flight;
    bool skipped = false;
  };
  static bool gpu_scene(const std::string& channel);
  std::unordered_map<std::string, Channel> pending_;
  size_t channel_epoch_ = 0;
  std::list<std::string> active_;
  std::unordered_map<std::string, std::list<std::string>::iterator> active_index_;
  std::vector<std::pair<std::string, double>> animating_;
  bool held_ = false;
  double publishes_ = 0;
  double skips_ = 0;
  double heals_ = 0;
};

LiveFrames& live_frames();

}  // namespace peach_image
