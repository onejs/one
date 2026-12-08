#include "scroll_seam_bridge.h"

#include <algorithm>
#include <atomic>
#include <cmath>

#include "../atomic_word.h"
#include "../../animation/animation_boundaries.h"

namespace peach::scroll {

void ScrollSeamBridge::bindArena(peach::animation::SharedSlotArena arena) {
  arena_ = arena;
}

ScrollSlotMirrorEntry* ScrollSeamBridge::findMirror(uint32_t surface_hash, uint32_t generation,
                                                    int32_t node_id) {
  for (auto& m : mirrors_) {
    if (m.surface_hash == surface_hash && m.generation == generation && m.node_id == node_id) {
      return &m;
    }
  }
  return nullptr;
}

const ScrollSlotMirrorEntry* ScrollSeamBridge::findMirror(uint32_t surface_hash,
                                                          uint32_t generation,
                                                          int32_t node_id) const {
  for (const auto& m : mirrors_) {
    if (m.surface_hash == surface_hash && m.generation == generation && m.node_id == node_id) {
      return &m;
    }
  }
  return nullptr;
}

bool ScrollSeamBridge::upsertMirror(const ScrollSlotMirrorEntry& entry) {
  if (ScrollSlotMirrorEntry* existing =
          findMirror(entry.surface_hash, entry.generation, entry.node_id)) {
    *existing = entry;
    return false;
  }
  mirrors_.push_back(entry);
  return true;
}

bool ScrollSeamBridge::retireMirror(uint32_t surface_hash, uint32_t generation, int32_t node_id) {
  const auto removed = std::erase_if(mirrors_, [&](const ScrollSlotMirrorEntry& m) {
    return m.surface_hash == surface_hash && m.generation == generation && m.node_id == node_id;
  });
  return removed > 0;
}

void ScrollSeamBridge::retireSurface(uint32_t surface_hash, uint32_t keep_generation) {
  std::erase_if(mirrors_, [&](const ScrollSlotMirrorEntry& m) {
    if (m.surface_hash != surface_hash) return false;
    return keep_generation == 0 || m.generation != keep_generation;
  });
}

bool ScrollSeamBridge::writeScrollOffset(uint32_t surface_hash, uint32_t generation,
                                         int32_t node_id, double x, double y,
                                         double sample_time_ms) {
  const ScrollSlotMirrorEntry* entry = findMirror(surface_hash, generation, node_id);
  if (!entry || !arena_.valid()) return false;
  if (entry->slot_version < 0 || static_cast<uint32_t>(entry->slot_version) >= arena_.capacity) {
    return false;
  }

  const double cur_ver = arena_.floats[entry->slot_version];
  const double base = std::isfinite(cur_ver) ? std::floor(cur_ver) : 0.0;
  const double odd = (static_cast<int64_t>(base) & 1) ? base : base + 1.0;
  arena_.floats[entry->slot_version] = odd;
  std::atomic_thread_fence(std::memory_order_release);

  if (entry->slot_x >= 0 && static_cast<uint32_t>(entry->slot_x) < arena_.capacity) {
    arena_.floats[entry->slot_x] = x;
  }
  if (entry->slot_y >= 0 && static_cast<uint32_t>(entry->slot_y) < arena_.capacity) {
    arena_.floats[entry->slot_y] = y;
  }
  if (entry->slot_sample_time >= 0 &&
      static_cast<uint32_t>(entry->slot_sample_time) < arena_.capacity) {
    arena_.floats[entry->slot_sample_time] = sample_time_ms;
  }

  std::atomic_thread_fence(std::memory_order_release);
  arena_.floats[entry->slot_version] = odd + 1.0;
  if (arena_.demand_epoch != nullptr) {
    peach::AtomicWord(*arena_.demand_epoch).fetch_add(1, std::memory_order_release);
  }

  if (entry->scene_slot >= 0) {
    peach_app_notify_scroll_offset_changed(entry->scene_slot, x, y);
  }
  return true;
}

bool ScrollSeamBridge::readScrollOffset(uint32_t surface_hash, uint32_t generation,
                                        int32_t node_id, double& out_x, double& out_y) const {
  const ScrollSlotMirrorEntry* entry = findMirror(surface_hash, generation, node_id);
  if (!entry || !arena_.valid()) return false;
  if (entry->slot_version < 0 || static_cast<uint32_t>(entry->slot_version) >= arena_.capacity ||
      entry->slot_x < 0 || static_cast<uint32_t>(entry->slot_x) >= arena_.capacity ||
      entry->slot_y < 0 || static_cast<uint32_t>(entry->slot_y) >= arena_.capacity) {
    return false;
  }

  for (int attempt = 0; attempt < 4; ++attempt) {
    const double before = arena_.floats[entry->slot_version];
    std::atomic_thread_fence(std::memory_order_acquire);
    if (!std::isfinite(before) || (static_cast<int64_t>(before) & 1) != 0) continue;
    const double x = arena_.floats[entry->slot_x];
    const double y = arena_.floats[entry->slot_y];
    std::atomic_thread_fence(std::memory_order_acquire);
    const double after = arena_.floats[entry->slot_version];
    if (before == after && std::isfinite(x) && std::isfinite(y)) {
      out_x = x;
      out_y = y;
      return true;
    }
  }
  return false;
}

bool ScrollSeamBridge::hasMirror(uint32_t surface_hash, uint32_t generation,
                                 int32_t node_id) const {
  return findMirror(surface_hash, generation, node_id) != nullptr;
}

void ScrollSeamBridge::collectPresentations(std::vector<ScrollPresentationRow>& out) const {
  out.clear();
  if (!arena_.valid()) return;
  out.reserve(mirrors_.size());

  auto read_opt = [&](int32_t slot) -> double {
    if (slot < 0 || static_cast<uint32_t>(slot) >= arena_.capacity) return 0.0;
    const double v = arena_.floats[slot];
    return std::isfinite(v) ? v : 0.0;
  };

  for (const auto& entry : mirrors_) {
    double x = 0.0;
    double y = 0.0;
    if (!readScrollOffset(entry.surface_hash, entry.generation, entry.node_id, x, y)) continue;
    ScrollPresentationRow row{};
    row.scene_slot = entry.scene_slot;
    row.surface_hash = entry.surface_hash;
    row.offset_x = x;
    row.offset_y = y;
    row.sample_time_ms = read_opt(entry.slot_sample_time);
    row.refresh_progress = read_opt(entry.slot_refresh_progress);
    row.refresh_holding = read_opt(entry.slot_refresh_holding);
    row.android_edge = read_opt(entry.slot_android_edge);
    row.has_effect =
        row.refresh_progress != 0.0 || row.refresh_holding != 0.0 || row.android_edge != 0.0;
    out.push_back(row);
  }
}

uint32_t ScrollSeamBridge::applyPresentationsToScene() {
  std::vector<ScrollPresentationRow> rows;
  collectPresentations(rows);
  std::vector<uint32_t> effect_surfaces;
  uint32_t applied = 0;
  for (const auto& row : rows) {
    if (row.scene_slot >= 0) {
      peach_app_notify_scroll_offset_changed(row.scene_slot, row.offset_x, row.offset_y);
      applied++;
    }
    if (row.has_effect &&
        std::find(effect_surfaces.begin(), effect_surfaces.end(), row.surface_hash) ==
            effect_surfaces.end()) {
      effect_surfaces.push_back(row.surface_hash);
    }
  }
  for (const uint32_t surface_hash : effect_surfaces) {
    peach_shell_forward_scroll_presentation(surface_hash);
  }
  return applied;
}

void ScrollSeamBridge::updateChromeState(const ScrollChromeState& state) {
  for (auto& existing : chrome_states_) {
    if (existing.scene_slot == state.scene_slot) {
      existing = state;
      return;
    }
  }
  chrome_states_.push_back(state);
}

bool ScrollSeamBridge::readChromeState(int32_t scene_slot, ScrollChromeState& out) const {
  for (const auto& existing : chrome_states_) {
    if (existing.scene_slot == scene_slot) {
      out = existing;
      return true;
    }
  }
  return false;
}

void ScrollSeamBridge::bindSurfaceMirrorPair(uint32_t surface_hash, double mirror_tracker,
                                             double mirror_surface) {
  for (auto& existing : surface_mirror_pairs_) {
    if (existing.surface_hash == surface_hash) {
      existing.mirror_tracker = mirror_tracker;
      existing.mirror_surface = mirror_surface;
      return;
    }
  }
  surface_mirror_pairs_.push_back(SurfaceMirrorPair{surface_hash, mirror_tracker, mirror_surface});
}

void ScrollSeamBridge::unbindSurfaceMirrorPair(uint32_t surface_hash) {
  std::erase_if(surface_mirror_pairs_, [surface_hash](const SurfaceMirrorPair& p) {
    return p.surface_hash == surface_hash;
  });
}

bool ScrollSeamBridge::resolveSurfaceMirrorPair(uint32_t surface_hash, double& out_tracker,
                                                double& out_surface) const {
  for (const auto& existing : surface_mirror_pairs_) {
    if (existing.surface_hash == surface_hash) {
      out_tracker = existing.mirror_tracker;
      out_surface = existing.mirror_surface;
      return true;
    }
  }
  out_tracker = 0.0;
  out_surface = 0.0;
  return false;
}

void ScrollSeamBridge::reset() {
  mirrors_.clear();
  chrome_states_.clear();
  surface_mirror_pairs_.clear();
}

ScrollSeamBridge& scrollSeamBridge() {
  static ScrollSeamBridge instance;
  return instance;
}

}  // namespace peach::scroll
