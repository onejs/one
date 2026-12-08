#include "batches.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace peach::world {
namespace {
constexpr uint32_t kNoShadowReceive = 0x20000000;
constexpr uint32_t kFresh = 0x40000000;
constexpr uint32_t kBillboard = 0x80000000;

constexpr uint32_t passBit(RenderPass pass) {
  return 1u << uint32_t(pass);
}

}

const Column* column(const Tick& tick, uint32_t component, uint32_t field) {
  const auto found = std::find_if(tick.columns.begin(), tick.columns.end(), [&](const auto& value) {
    return value.layout.component == component && value.layout.field == field;
  });
  return found == tick.columns.end() || found->bytes.empty() ? nullptr : &*found;
}

uint32_t word(const Column* source, uint32_t index, uint32_t lane) {
  if (!source) return 0;
  const size_t offset = size_t(index) * source->layout.stride + size_t(lane) * sizeof(uint32_t);
  if (offset + sizeof(uint32_t) > source->bytes.size()) return 0;
  uint32_t value;
  std::memcpy(&value, source->bytes.data() + offset, sizeof(value));
  return value;
}

float scalar(const Column* source, uint32_t index, uint32_t lane) {
  return std::bit_cast<float>(word(source, index, lane));
}

bool present(const Column* mask, uint32_t component, uint32_t index) {
  return word(mask, index, component >> 5) & (1u << (component & 31));
}

bool SceneBatches::rebuild(const Ticks& ticks, const RenderSchema& schema,
    std::span<const MeshBounds> meshes, std::span<const MaterialFlags> materials) {
  groups.clear();
  direct_.clear();
  candidates.clear();
  missingAssets.clear();
  cameraBatches_.clear();
  for (auto& records : draws) records.clear();
  const auto& now = *ticks.current;
  const auto& before = *ticks.previous;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto ids = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto lastMask = column(before, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto lastIds = column(before, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto meshIds = column(now, schema.model, 0);
  const auto materialIds = column(now, schema.model, 1);
  const auto directColumns = [&](uint32_t component) {
    return std::array{column(now, component, 0), column(now, component, 1), column(now, component, 2)};
  };
  const auto instanceColumns = directColumns(schema.instances);
  const auto particleColumns = directColumns(schema.particles);
  const auto layersColumn = column(now, schema.layers, 0);
  const auto layersOf = [&](uint32_t index) {
    return present(mask, schema.layers, index) ? word(layersColumn, index) : 1u;
  };
  if (!mask || !ids || (!meshIds && !instanceColumns[0] && !particleColumns[0])) return true;

  meshIndex_.clear();
  meshIndex_.reserve(meshes.size());
  for (uint32_t i = 0; i < meshes.size(); ++i) meshIndex_[meshes[i].id] = i;

  materialIndex_.clear();
  materialIndex_.reserve(materials.size() + 1);
  for (uint32_t i = 0; i < materials.size(); ++i) {
    materialIndex_[materials[i].id] = i;
    if (materials[i].defaultMaterial) materialIndex_.emplace(0u, i);
  }

  pairs_.assign(meshes.size() * materials.size(), {});
  const auto assetIndex = [&](auto& index, uint32_t id) {
    auto [found, missing] = index.try_emplace(id, UINT32_MAX);
    if (missing && id) missingAssets.push_back(id);
    return found->second;
  };
  const auto pairFor = [&](uint32_t index) -> Pair* {
    const uint32_t mesh = assetIndex(meshIndex_, word(meshIds, index));
    const uint32_t material = assetIndex(materialIndex_, word(materialIds, index));
    if (mesh == UINT32_MAX || material == UINT32_MAX) return nullptr;
    return &pairs_[material * meshes.size() + mesh];
  };
  const auto drawable = [&](uint32_t index) {
    return present(mask, schema.transform, index) &&
        !present(mask, schema.hidden, index) && !present(mask, schema.inheritedHidden, index) &&
        layersOf(index);
  };
  const auto instanceEntry = [&](uint32_t index, uint32_t render) {
    uint32_t entry = index;
    if (present(mask, schema.billboard, index)) entry |= kBillboard;
    if (present(mask, schema.noShadowReceive, index)) entry |= kNoShadowReceive;
    if (word(ids, index) != word(lastIds, index) || !present(lastMask, schema.transform, index) ||
        !present(lastMask, render, index)) entry |= kFresh;
    return entry;
  };
  for (uint32_t index = 0; index < now.extent; ++index) {
    if (!drawable(index)) continue;
    const bool particle = present(mask, schema.particles, index);
    if (particle || present(mask, schema.instances, index)) {
      const auto& columns = particle ? particleColumns : instanceColumns;
      const uint32_t requested = word(columns[2], index);
      const uint32_t count = particle ? std::min(requested, 1u << 21) : requested;
      if (!count) continue;
      const uint32_t mesh = assetIndex(meshIndex_, word(columns[0], index));
      const uint32_t material = assetIndex(materialIndex_, word(columns[1], index));
      if (mesh == UINT32_MAX || material == UINT32_MAX) continue;
      const uint32_t layers = layersOf(index);
      const bool shadows = materials[material].shadows && !present(mask, schema.noShadowCast, index);
      const auto entry = instanceEntry(index, particle ? schema.particles : schema.instances);
      direct_.push_back({mesh, material, entry, count, layers,
          shadows ? layers : 0u, true});
      candidates.push_back({entry, 0, 0, UINT32_MAX, 0, 0.f, layers});
    } else if (present(mask, schema.model, index)) {
      if (auto* pair = pairFor(index)) pair->count++;
    }
  }


  uint32_t offset = 0;
  for (uint32_t material = 0; material < materials.size(); ++material) {
    const auto& flags = materials[material];
    for (uint32_t mesh = 0; mesh < meshes.size(); ++mesh) {
      auto& pair = pairs_[material * meshes.size() + mesh];
      if (!pair.count) continue;
      pair.batch = uint32_t(groups.size());
      groups.push_back({mesh, material, offset, pair.count});
      offset += pair.count;
      for (auto& records : draws) records.push_back({meshes[mesh].indexCount, 0});
      if (!flags.opaque) draws[size_t(RenderPass::Main)].back().instances = pair.count;
    }
    for (const auto& direct : direct_) if (direct.material == material) {
      groups.push_back(direct);
      for (auto& records : draws) records.push_back({});
    }
  }

  candidates.reserve(offset + direct_.size());
  for (uint32_t index = 0; index < now.extent; ++index) {
    if (!present(mask, schema.model, index) || present(mask, schema.instances, index) ||
        present(mask, schema.particles, index) || !drawable(index)) continue;
    auto* pair = pairFor(index);
    if (!pair) continue;
    auto& batch = groups[pair->batch];
    const auto& flags = materials[batch.material];
    const uint32_t layers = layersOf(index);
    batch.layers |= layers;
    const uint32_t entry = instanceEntry(index, schema.model);
    uint32_t passes = passBit(RenderPass::Main);
    if (flags.opaque) passes |= passBit(RenderPass::Reflection);
    if (flags.shadows && !present(mask, schema.noShadowCast, index)) {
      passes |= passBit(RenderPass::NearShadow) | passBit(RenderPass::MiddleShadow) |
          passBit(RenderPass::FarShadow) | passBit(RenderPass::Cascade3Shadow) | passBit(RenderPass::Atlas);
      batch.shadowLayers |= layers;
    }
    candidates.push_back({entry, pair->batch, batch.offset, flags.opaque ? UINT32_MAX : pair->next++,
        passes, flags.displaced ? -1.0f : meshes[batch.mesh].radius, layers});
  }
  return true;
}

const SceneBatches::CameraBatches& SceneBatches::forLayers(uint32_t layers) {
  const auto it = std::ranges::find(cameraBatches_, layers, &CameraBatches::layers);
  if (it != cameraBatches_.end()) return *it;
  auto& view = cameraBatches_.emplace_back();
  view.layers = layers;
  view.draws = draws[size_t(RenderPass::Main)];
  view.order.resize(candidates.size());
  for (auto& draw : view.draws) draw.instances = 0;
  for (size_t i = 0; i < candidates.size(); ++i) {
    const auto& candidate = candidates[i];
    if (!(candidate.layers & layers) || !candidate.passes) continue;
    ++view.instances;
    if (candidate.order != UINT32_MAX) view.order[i] = view.draws[candidate.batch].instances++;
  }
  return view;
}

}
