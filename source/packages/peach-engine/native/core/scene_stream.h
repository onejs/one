#ifndef PEACH_CORE_SCENE_STREAM_H_
#define PEACH_CORE_SCENE_STREAM_H_

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <vector>

struct peach_scene_owner;

namespace peach_core_scene {

class SceneStream {
 public:
  static constexpr uint32_t kMaxBytes = 64u * 1024u * 1024u;
  static constexpr uint32_t kDeflated = 1;
  static constexpr uint32_t kRasterReferences = 2;
  static constexpr uint32_t kSparse = 4;
  static constexpr uint32_t kRolling = 64;

  struct Encoded {
    std::span<const uint8_t> bytes;
    uint32_t flags;
  };

  Encoded encode(std::span<const uint8_t> packet, bool full, bool sparse);
  std::span<uint8_t> decode(std::span<uint8_t> bytes, uint32_t size,
                            uint32_t flags, bool full);
  std::span<const uint8_t> packRasterReferences(std::span<const uint8_t> packet, bool full);
  std::span<uint8_t> unpackRasterReferences(std::span<uint8_t> packet, bool full);
  void accept(std::span<const uint8_t> packet, bool full);

 private:
  struct CachedRaster {
    uint64_t hash = 0;
    std::vector<uint8_t> bytes;
  };
  bool rewriteRasters(std::span<const uint8_t> packet, bool packing);
  void rememberRaster(std::span<const uint8_t> pixels, uint64_t hash);
  void resetRasters();

  uint8_t* ensureScratch(size_t needed);
  std::span<uint8_t> expandChanges(std::span<const uint8_t> bytes, size_t size);
  bool collectChanges(std::span<const uint8_t> packet);

  std::array<uint8_t, 32768> dictionary_;
  uint32_t used_ = 0;
  std::unique_ptr<uint8_t[]> scratch_;
  size_t scratchCapacity_ = 0;
  std::vector<uint8_t> rasterPacket_;
  std::vector<uint8_t> previous_, changes_;
  std::deque<CachedRaster> rasters_;
  size_t rasterBytes_ = 0;
  uint64_t firstRaster_ = 0;
  bool rasterReadPending_ = false;
};

bool readRemoteSceneOwner(std::span<const uint8_t> packet, const peach_scene_owner& expectedSender,
                          bool full, peach_scene_owner& sender);

}  // namespace peach_core_scene

#endif
