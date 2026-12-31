#pragma once

#include "cull.h"
#include "frame_core.h"
#include "world.h"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <vector>

namespace peach::world {

struct RenderSchema {
  uint32_t transform = 0;
  uint32_t globalTransform = 0;
  uint32_t parent = 0;
  uint32_t model = 0;
  uint32_t layers = 0;
  uint32_t hidden = 0;
  uint32_t inheritedHidden = 0;
  uint32_t billboard = 0;
  uint32_t noShadowCast = 0;
  uint32_t noShadowReceive = 0;
  uint32_t directionalLight = 0;
  uint32_t pointLight = 0;
  uint32_t spotLight = 0;
  uint32_t shadow = 0;
  uint32_t cascades = 0;
  uint32_t shadowBounds = 0;
  uint32_t perspectiveCamera = 0;
  uint32_t orthographicCamera = 0;
  uint32_t camera = 0;
  uint32_t volume = 0;
  uint32_t sky = 0;
  uint32_t ambient = 0;
  uint32_t fog = 0;
  uint32_t exposure = 0;
  uint32_t bloom = 0;
  uint32_t tonemap = 0;
  uint32_t environmentLight = 0;
  uint32_t planarReflection = 0;
  uint32_t pickable = 0;
  uint32_t pointerBackground = 0;
  uint32_t pointerTarget = 0;
  uint32_t ao = 0;
  uint32_t grade = 0;
  uint32_t vignette = 0;
  uint32_t grain = 0;
  uint32_t effect = 0;
  uint32_t instances = 0;
  uint32_t orbitController = 0;
  uint32_t particles = 0;
  uint32_t skybox = 0, atmosphere = 0, reflectionProbe = 0;
  uint32_t areaLight = 0, volumetricFog = 0, depthOfField = 0, motionBlur = 0;
  uint32_t compute = 0;
  uint32_t lightProbes = 0;
  uint32_t ssr = 0;

  static constexpr size_t words = 49;
  // published bundles keep sending the schema they were built with. words are only ever
  // appended. a bundle that stops short has none of the later components, and words past the
  // ones this engine knows are ignored.
  static constexpr size_t published = 46;
  static RenderSchema fromIds(std::span<const uint32_t> sent) {
    std::array<uint32_t, words> ids{};
    std::copy_n(sent.begin(), std::min(sent.size(), words), ids.begin());
    return RenderSchema{
        ids[0], ids[1], ids[2], ids[3], ids[4], ids[5], ids[6], ids[7], ids[8], ids[9],
        ids[10], ids[11], ids[12], ids[13], ids[14], ids[15], ids[16], ids[17], ids[18], ids[19],
        ids[20], ids[21], ids[22], ids[23], ids[24], ids[25], ids[26], ids[27], ids[28], ids[29],
        ids[30], ids[31], ids[32], ids[33], ids[34], ids[35], ids[36], ids[37], ids[38],
        ids[39], ids[40], ids[41], ids[42], ids[43], ids[44], ids[45], ids[46], ids[47], ids[48],
    };
  }
};

struct MeshLod {
  uint32_t mesh;
  // drawn while the mesh covers less than this share of the view's height
  float below;
};

struct MeshBounds {
  uint32_t id;
  uint32_t indexCount;
  // negative when the vertices can leave it, so the mesh is never culled
  float radius;
  std::vector<MeshLod> lods;
};

struct MaterialFlags {
  uint32_t id;
  bool opaque;
  bool liquid;
  bool ocean;
  bool shadows;
  bool displaced;
  bool defaultMaterial;
  bool depthWrite;
  // tonemapped: false, drawn into the display layer after post
  bool display = false;
  bool levels = false;
  bool ssr = false;
};

struct Batch {
  static constexpr uint32_t kNoCount = UINT32_MAX;
  static constexpr uint32_t kMissingCount = UINT32_MAX - 1;
  uint32_t mesh, material, offset, count;
  uint32_t layers = 0, shadowLayers = 0;
  bool direct = false;
  uint32_t particleState = UINT32_MAX;
  // index of the indirect arguments a GPU-counted Instances batch draws with,
  // or kMissingCount while its count buffer is unavailable
  uint32_t countState = kNoCount;
  uint32_t uniformOffset = 0;
  // which level of its mesh a sorted Instances batch draws, below what size, and where its lists are
  uint32_t level = UINT32_MAX, below = 0, levelState = UINT32_MAX;
  uint32_t drawn() const { return countState == kNoCount && (level == UINT32_MAX || !level) ? count : 0; }
};

constexpr uint32_t kMaxLevels = 8;

struct SceneBatches {
  struct CameraBatches {
    uint32_t layers = 0;
    std::vector<uint32_t> order;
    std::vector<IndirectDraw> draws;
    uint32_t instances = 0;
  };

  std::vector<Batch> groups;
  std::vector<Candidate> candidates;
  std::vector<uint32_t> missingAssets;
  std::array<std::vector<IndirectDraw>, size_t(RenderPass::Count)> draws;
  bool indirectFirstInstance = false;
  // whether any Instances batch is sorted into levels
  bool levels = false;
  // the triangles of every model that others could hide, at its simplest level
  uint64_t hideable = 0;
  // whether a model of the last tick is gone, so what it hid has to be drawn again
  bool uncovered = false;
  // range of candidates whose kFresh flag was cleared in place on a fast-path tick
  Range freshPatch{};
  size_t modelCount() const { return modelCount_; }

  bool update(const Ticks& ticks, std::optional<uint64_t> lastTick, const RenderSchema& schema,
      std::span<const MeshBounds> meshes, std::span<const MaterialFlags> materials);
  const CameraBatches& forLayers(uint32_t layers);

 private:
  struct MaterialList {
    uint32_t first = UINT32_MAX;
    std::vector<Batch> direct;
  };
  std::vector<MaterialList> byMaterial_;
  std::vector<uint32_t> byMesh_;
  struct AssetIndex {
    struct Slot {
      uint32_t id = 0, index = UINT32_MAX;
    };
    std::vector<Slot> slots;
    Slot& lookup(uint32_t id);
  };
  AssetIndex meshIndex_, materialIndex_;
  struct Level {
    uint32_t row, mesh, material, sizes, next;
    float radius;
    uint32_t batch = 0;
  };
  std::vector<Level> models_;
  size_t modelCount_ = 0;
  bool fresh_ = false;
  bool directFresh_ = false;
  std::vector<CameraBatches> cameraBatches_;
};

const Column* column(const Tick& tick, uint32_t component, uint32_t field);
bool present(const Column* mask, uint32_t component, uint32_t index);
uint32_t word(const Column* source, uint32_t index, uint32_t lane = 0);
float scalar(const Column* source, uint32_t index, uint32_t lane = 0);

}
