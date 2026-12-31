#include "batches.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace peach::world {
namespace {
constexpr uint32_t kNoShadowReceive = 0x20000000;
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

SceneBatches::AssetIndex::Slot& SceneBatches::AssetIndex::lookup(uint32_t id) {
  const size_t mask = slots.size() - 1;
  size_t i = (id * 2654435769u) & mask;
  while (slots[i].index != UINT32_MAX && slots[i].id != id) i = (i + 1) & mask;
  return slots[i];
}

bool SceneBatches::update(const Ticks& ticks, std::optional<uint64_t> lastTick,
    const RenderSchema& schema, std::span<const MeshBounds> meshes, std::span<const MaterialFlags> materials) {
  const auto& now = *ticks.current;
  const auto& before = *ticks.previous;
  freshPatch = {};
  if (!lastTick) {
    // one spare material entry aliases the default at id zero. leave at least
    // half the slots empty so a missing asset always terminates its probe.
    meshIndex_.slots.assign(std::bit_ceil(meshes.size() * 2), {});
    materialIndex_.slots.assign(std::bit_ceil((materials.size() + 1) * 2), {});
    for (uint32_t i = 0; i < meshes.size(); ++i) {
      meshIndex_.lookup(meshes[i].id) = {meshes[i].id, i};
    }
    for (uint32_t i = 0; i < materials.size(); ++i) {
      materialIndex_.lookup(materials[i].id) = {materials[i].id, i};
      if (materials[i].defaultMaterial && materialIndex_.lookup(0).index == UINT32_MAX)
        materialIndex_.lookup(0) = {0, i};
    }
  } else if (*lastTick == before.number && now.capacity == before.capacity &&
      now.extent == before.extent && !directFresh_ && missingAssets.empty() &&
      now.columns.size() == before.columns.size()) {
    // a new instance suppresses interpolation for just one tick. poses and
    // tints stream independently of batch membership.
    const Column* instCounts = nullptr;
    const Column* prevInstCounts = nullptr;
    bool unchanged = true;
    for (size_t c = 0; c < now.columns.size(); ++c) {
      const auto& col = now.columns[c];
      const auto& previous = before.columns[c];
      if (col.dirty.first >= col.dirty.end) continue;
      const auto component = col.layout.component;
      const auto field = col.layout.field;
      if (component == schema.instances && field == 2) {
        instCounts = &col;
        prevInstCounts = &previous;
        continue;
      }
      const bool affectsBatch = component == PEACH_WORLD_ENTITIES || component == schema.layers ||
          (component == schema.model && field < 2) ||
          (component == schema.instances && field < 2) ||
          (component == schema.particles && field < 3);
      if (!affectsBatch) continue;
      if (col.bytes.size() != previous.bytes.size()) {
        unchanged = false;
        break;
      }
      const size_t stride = col.layout.stride;
      const size_t first = size_t(col.dirty.first) * stride;
      const size_t end = std::min(size_t(std::min(col.dirty.end, now.extent)) * stride, col.bytes.size());
      if (first < end && std::memcmp(col.bytes.data() + first, previous.bytes.data() + first, end - first)) {
        unchanged = false;
        break;
      }
    }
    if (unchanged) {
      bool keep = !instCounts;
      if (!keep) {
        const uint32_t end = std::min(instCounts->dirty.end, now.extent);
        keep = true;
        for (uint32_t i = instCounts->dirty.first; i < end; ++i) {
          const uint32_t nextCount = word(instCounts, i), prevCount = word(prevInstCounts, i);
          if (nextCount != prevCount && (!nextCount || !prevCount)) {
            keep = false;
            break;
          }
        }
        if (keep) {
          const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
          for (auto& batch : groups) {
            const uint32_t row = batch.offset & 0xfffff;
            if (!batch.direct || present(mask, schema.particles, row)) continue;
            const uint32_t nextCount = word(instCounts, row);
            if (batch.level != UINT32_MAX && nextCount != batch.count) {
              keep = false;
              break;
            }
            batch.count = nextCount;
          }
        }
      }
      if (keep) {
        if (fresh_) {
          for (uint32_t i = 0; i < candidates.size(); ++i) {
            if (candidates[i].instance & kFresh) {
              candidates[i].instance &= ~kFresh;
              freshPatch.merge({i, i + 1});
            }
          }
          fresh_ = false;
          uncovered = false;
        }
        return false;
      }
    }
  }
  fresh_ = false;
  directFresh_ = false;
  models_.clear();
  size_t known = std::exchange(modelCount_, 0);
  levels = false;
  groups.clear();
  candidates.clear();
  missingAssets.clear();
  cameraBatches_.clear();
  for (auto& records : draws) records.clear();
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

  byMesh_.assign(meshes.size(), UINT32_MAX);
  byMaterial_.resize(materials.size());
  for (auto& list : byMaterial_) {
    list.first = UINT32_MAX;
    list.direct.clear();
  }
  const auto assetIndex = [&](AssetIndex& index, uint32_t id) {
    const auto found = index.lookup(id).index;
    if (found == UINT32_MAX && id && std::ranges::find(missingAssets, id) == missingAssets.end())
      missingAssets.push_back(id);
    return found;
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
        !present(lastMask, render, index) ||
        present(lastMask, schema.hidden, index) || present(lastMask, schema.inheritedHidden, index)) {
      entry |= kFresh;
      fresh_ = true;
    }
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
      if (entry & kFresh) directFresh_ = true;
      auto& direct = byMaterial_[material].direct;
      direct.push_back({mesh, material, entry, count, layers,
          shadows ? layers : 0u, true});
      if (!particle && materials[material].levels) {
        levels = true;
        direct.back().level = 0;
        for (const auto& lod : meshes[mesh].lods) {
          const uint32_t next = assetIndex(meshIndex_, lod.mesh), level = direct.back().level + 1;
          if (next == UINT32_MAX || level == kMaxLevels) continue;
          auto batch = direct.back();
          batch.mesh = next;
          batch.level = level;
          batch.below = sizeStep(lod.below);
          direct.push_back(batch);
        }
      }
      candidates.push_back({entry, 0, 0, UINT32_MAX, 0, 0.f, layers});
    } else if (present(mask, schema.model, index)) {
      const uint32_t mesh = assetIndex(meshIndex_, word(meshIds, index));
      const uint32_t material = assetIndex(materialIndex_, word(materialIds, index));
      if (mesh == UINT32_MAX || material == UINT32_MAX) continue;
      ++modelCount_;
      uint32_t level = mesh, upper = kAnySize;
      const auto place = [&](uint32_t sizes) {
        models_.push_back({index, level, material, sizes, byMesh_[level], meshes[mesh].radius});
        byMesh_[level] = uint32_t(models_.size() - 1);
      };
      // blended models keep one level, because their draw order is fixed before the size is known
      if (materials[material].opaque) for (const auto& lod : meshes[mesh].lods) {
        const uint32_t next = assetIndex(meshIndex_, lod.mesh);
        // the level above stands in until this one loads
        if (next == UINT32_MAX) continue;
        const uint32_t below = sizeStep(lod.below);
        place(upper << 12 | below);
        level = next;
        upper = below;
      }
      place(upper == kAnySize ? 0 : upper << 12);
    }
  }

  // prepend twice to keep entity order within each mesh. visiting meshes backwards
  // gives every material its mesh order without a table of all possible pairs.
  for (size_t mesh = byMesh_.size(); mesh > 0; --mesh) {
    auto i = byMesh_[mesh - 1];
    while (i != UINT32_MAX) {
      auto& model = models_[i];
      auto& first = byMaterial_[model.material].first;
      const auto next = model.next;
      model.next = first;
      first = i;
      i = next;
    }
  }

  uint32_t offset = 0;
  for (uint32_t material = 0; material < materials.size(); ++material) {
    const auto& list = byMaterial_[material];
    uint32_t mesh = UINT32_MAX;
    for (auto i = list.first; i != UINT32_MAX; i = models_[i].next) {
      auto& model = models_[i];
      if (mesh != model.mesh) {
        mesh = model.mesh;
        groups.push_back({mesh, material, offset, 0});
        for (auto& records : draws)
          records.push_back({meshes[mesh].indexCount, 0, 0, 0, indirectFirstInstance ? offset : 0});
      }
      model.batch = uint32_t(groups.size() - 1);
      ++groups.back().count;
      ++offset;
    }
    for (const auto& direct : list.direct) {
      groups.push_back(direct);
      for (auto& records : draws) records.push_back({});
    }
  }
  candidates.reserve(offset + candidates.size());
  hideable = 0;
  for (const auto& model : models_) {
    auto& batch = groups[model.batch];
    const uint32_t index = model.row, sizes = model.sizes;
    const float radius = model.radius;
    const auto& flags = materials[batch.material];
    const uint32_t layers = layersOf(index);
    batch.layers |= layers;
    const uint32_t entry = instanceEntry(index, schema.model);
    uint32_t passes = passBit(RenderPass::Main);
    if (flags.opaque) passes |= passBit(RenderPass::Reflection);
    if (flags.opaque && !flags.displaced && radius >= 0) {
      passes |= kMayHide;
      if (!(sizes & kAnySize)) hideable += meshes[batch.mesh].indexCount / 3;
    }
    if (!(sizes & kAnySize) && entry & kFresh) ++known;
    if (flags.shadows && !present(mask, schema.noShadowCast, index)) {
      passes |= passBit(RenderPass::NearShadow) | passBit(RenderPass::MiddleShadow) |
          passBit(RenderPass::FarShadow) | passBit(RenderPass::Cascade3Shadow) | passBit(RenderPass::Atlas);
      batch.shadowLayers |= layers;
    }
    candidates.push_back({entry, model.batch, batch.offset,
        flags.opaque ? UINT32_MAX : draws[size_t(RenderPass::Main)][model.batch].instances++,
        passes | sizes << kSizeShift, flags.displaced ? -std::abs(radius) : radius, layers});
  }
  uncovered = known > modelCount_;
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
    // the levels of one model count once
    const uint32_t sizes = candidate.passes >> kSizeShift;
    if (!sizes || sizes >> 12 == kAnySize) ++view.instances;
    if (candidate.order != UINT32_MAX) view.order[i] = view.draws[candidate.batch].instances++;
  }
  return view;
}

}
