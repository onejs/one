#ifndef PEACH_COMPOSITE_MIRROR_SURFACES_H_
#define PEACH_COMPOSITE_MIRROR_SURFACES_H_

#include "../core/scene_import.h"
#include "../core/scene_slots.h"
#include "../core/scene_snapshot.h"
#include "../paint/paint_facts.h"

#include <array>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace peach_composite {
struct MirrorSurface {
  double generation;
  peach_node root;
};

struct MirrorPacketOwner {
  uint64_t publisher;
  uint32_t surface;
  double sequence;
  uint64_t order;
  bool sameOwner(uint64_t publisherId, uint32_t surfaceId) const {
    return publisher == publisherId && surface == surfaceId;
  }
};

using MirrorSource = std::variant<MirrorSurface, MirrorPacketOwner>;

inline std::map<std::string, MirrorSource, std::less<>>& mirrorSurfaces() {
  static std::map<std::string, MirrorSource, std::less<>> surfaces;
  return surfaces;
}

inline std::optional<MirrorSurface> mirrorSurface(std::string_view surface) {
  const auto& surfaces = mirrorSurfaces();
  const auto found = surfaces.find(surface);
  if (found == surfaces.end()) return std::nullopt;
  if (const auto* classic = std::get_if<MirrorSurface>(&found->second)) return *classic;
  const auto& owner = std::get<MirrorPacketOwner>(found->second);
  const auto state = peach_core_scene::sceneSlots().imports().ownerState(owner.publisher, owner.surface);
  if (!state) return std::nullopt;
  return MirrorSurface{double(state->generation), state->root};
}

inline int mirrorRootSlot(const MirrorSurface& surface) {
  return peach_core_scene::sceneSlots().resolve(surface.root);
}

inline peach_node mirrorSourceNode(std::string_view surface, uint32_t generation, peach_node source) {
  const auto& routes = mirrorSurfaces();
  const auto route = routes.find(surface);
  const auto* owner = route == routes.end() ? nullptr : std::get_if<MirrorPacketOwner>(&route->second);
  return owner ? peach_core_scene::sceneSlots().imports().resolve(
      {{owner->publisher, owner->surface, generation}, source}) : PEACH_NODE_NONE;
}

// the slot of the node an imported surface's current generation tags `tag`, -1 for none
inline int mirrorTaggedSlot(std::string_view surface, double generation, int tag) {
  const auto& routes = mirrorSurfaces();
  const auto route = routes.find(surface);
  const auto* owner = route == routes.end() ? nullptr : std::get_if<MirrorPacketOwner>(&route->second);
  if (!owner) return -1;
  auto& nodes = peach_core_scene::sceneSlots();
  const auto& imports = nodes.imports();
  const auto state = imports.ownerState(owner->publisher, owner->surface);
  if (!state || (generation > 0 && double(state->generation) != generation)) return -1;
  return nodes.resolve(imports.tagged(owner->publisher, owner->surface, tag));
}

inline int mirrorNodeSlot(uint32_t surface, double generation, int tag) {
  const auto& routes = mirrorSurfaces();
  const auto route = routes.find(peach_paint::paintStrings[surface]);
  const auto* owner = route == routes.end() ? nullptr : std::get_if<MirrorPacketOwner>(&route->second);
  if (owner) {
    auto& nodes = peach_core_scene::sceneSlots();
    const auto& imports = nodes.imports();
    const auto state = imports.ownerState(owner->publisher, owner->surface);
    if (!state || state->generation != generation) return -1;
    return nodes.resolve(imports.tagged(owner->publisher, owner->surface, tag));
  }
  const auto found = peach_paint::paintNodeSlots.find({surface, generation, tag});
  return found == peach_paint::paintNodeSlots.end() ? -1 : found->second;
}

inline peach_node mirrorNodeHandle(uint32_t surface, int tag) {
  const auto& surfaces = mirrorSurfaces();
  const auto route = surfaces.find(peach_paint::paintStrings[surface]);
  if (route == surfaces.end()) return PEACH_NODE_NONE;
  auto& table = peach_core_scene::sceneSlots();
  if (const auto* owner = std::get_if<MirrorPacketOwner>(&route->second))
    return table.imports().tagged(owner->publisher, owner->surface, tag);
  const auto generation = std::get<MirrorSurface>(route->second).generation;
  const auto found = peach_paint::paintNodeSlots.find({surface, generation, tag});
  return found == peach_paint::paintNodeSlots.end() ? PEACH_NODE_NONE : table.handle(found->second);
}

inline uint64_t& nextPacketRouteOrder() {
  static uint64_t order = 0;
  return order;
}

inline std::vector<char>& packetRouteName() {
  static std::vector<char> name;
  return name;
}

inline std::vector<std::string>& packetRouteTable() {
  static std::vector<std::string> names;
  return names;
}

inline uint32_t packetRouteIntern(size_t length) {
  const auto& input = packetRouteName();
  if (!length || length > input.size()) return 0;
  const std::string_view key(input.data(), length);
  auto& names = packetRouteTable();
  for (size_t i = 0; i < names.size(); ++i)
    if (names[i] == key) return uint32_t(i + 1);
  if (names.size() >= 64) return 0;
  names.emplace_back(key);
  return uint32_t(names.size());
}

inline std::string_view packetRouteNameById(uint32_t id) {
  const auto& names = packetRouteTable();
  if (!id || id > names.size()) return {};
  return names[id - 1];
}

enum class PacketRoute { read, prepare, accept, drop, refuse, exists };
enum class PacketAdmission { stale, applyPacket, reuse, resync };

inline void snapshotPacketRoutes(peach_core_scene::SnapshotWriter& out) {
  const auto& surfaces = mirrorSurfaces();
  uint32_t count = 0;
  for (const auto& entry : surfaces)
    count += std::holds_alternative<MirrorPacketOwner>(entry.second);
  out.value(nextPacketRouteOrder());
  out.value(count);
  for (const auto& [name, source] : surfaces) {
    const auto* packet = std::get_if<MirrorPacketOwner>(&source);
    if (!packet) continue;
    out.string(name);
    out.value(packet->publisher);
    out.value(packet->surface);
    out.value(packet->sequence);
    out.value(packet->order);
  }
}

inline void restorePacketRoutes(peach_core_scene::SnapshotReader& in) {
  auto& surfaces = mirrorSurfaces();
  std::erase_if(surfaces, [](const auto& entry) {
    return std::holds_alternative<MirrorPacketOwner>(entry.second);
  });
  nextPacketRouteOrder() = in.value<uint64_t>();
  const auto count = in.value<uint32_t>();
  for (uint32_t index = 0; index < count; ++index) {
    auto name = in.string();
    const MirrorPacketOwner packet{
      in.value<uint64_t>(), in.value<uint32_t>(), in.value<double>(), in.value<uint64_t>()
    };
    surfaces.insert_or_assign(std::move(name), packet);
  }
}

inline peach_node packetTagged(int32_t tag, std::string_view* surface = nullptr) {
  const auto& imports = peach_core_scene::sceneSlots().imports();
  uint64_t first = std::numeric_limits<uint64_t>::max();
  peach_node result = PEACH_NODE_NONE;
  for (const auto& [name, source] : mirrorSurfaces()) {
    const auto* owner = std::get_if<MirrorPacketOwner>(&source);
    if (!owner || owner->order >= first) continue;
    const auto node = imports.tagged(owner->publisher, owner->surface, tag);
    if (!node) continue;
    first = owner->order;
    result = node;
    if (surface) *surface = name;
  }
  return result;
}

inline void writePacketSurfaceNames(peach_core_scene::SnapshotWriter& out) {
  std::map<uint64_t, std::string_view> names;
  for (const auto& [name, source] : mirrorSurfaces())
    if (const auto* owner = std::get_if<MirrorPacketOwner>(&source))
      names.emplace(owner->order, name);
  for (const auto& entry : names) out.string(entry.second);
}

inline uintptr_t packetRoute(PacketRoute op, std::string_view name, uint64_t publisher, uint32_t surface,
                             uint32_t generation, double sequence, bool full) {
  if (name.empty()) return 0;
  auto& surfaces = mirrorSurfaces();
  static std::set<std::string, std::less<>> awaitingFull;
  const auto found = surfaces.find(name);
  const auto* owner = found == surfaces.end() ? nullptr
      : std::get_if<MirrorPacketOwner>(&found->second);
  if (op == PacketRoute::exists) return owner != nullptr;
  if (op == PacketRoute::refuse)
    return awaitingFull.emplace(name).second || full;
  if (op == PacketRoute::accept || op == PacketRoute::drop) {
    const auto waiting = awaitingFull.find(name);
    if (waiting != awaitingFull.end()) awaitingFull.erase(waiting);
    if (op == PacketRoute::accept) {
      const MirrorPacketOwner next{
        publisher, surface, sequence, owner ? owner->order : ++nextPacketRouteOrder()
      };
      if (found == surfaces.end()) surfaces.emplace(name, next);
      else found->second = next;
      if (peach_core_scene::importedSceneCommittedObserver)
        peach_core_scene::importedSceneCommittedObserver();
    } else if (owner) surfaces.erase(found);
    return 0;
  }
  const auto state = owner
      ? peach_core_scene::sceneSlots().imports().ownerState(owner->publisher, owner->surface)
      : std::nullopt;
  if (op == PacketRoute::prepare) {
    const bool current = state && state->generation == generation;
    const bool same = owner && owner->sameOwner(publisher, surface);
    if (state && (generation < state->generation ||
        (current && same && sequence <= owner->sequence)))
      return uintptr_t(PacketAdmission::stale);
    if (!publisher) return uintptr_t(current && !full ? PacketAdmission::reuse : PacketAdmission::resync);
    if (!current && !full) return uintptr_t(PacketAdmission::resync);
    if (current && state->root && !same && !full) return uintptr_t(PacketAdmission::resync);
    if (!same)
      for (const auto& [key, source] : surfaces) {
        const auto* packet = std::get_if<MirrorPacketOwner>(&source);
        if (packet && packet->sameOwner(publisher, surface)) return uintptr_t(PacketAdmission::resync);
      }
    return uintptr_t(PacketAdmission::applyPacket);
  }
  if (op != PacketRoute::read || !state) return 0;
  static std::array<uint32_t, 5> result;
  result = {state->generation, uint32_t(peach_core_scene::sceneSlots().resolve(state->root)),
            uint32_t(owner->publisher), uint32_t(owner->publisher >> 32), owner->surface};
  return reinterpret_cast<uintptr_t>(result.data());
}

inline uintptr_t packetRoute(PacketRoute op, size_t length, uint64_t publisher, uint32_t surface,
                             uint32_t generation, double sequence, bool full) {
  const auto& input = packetRouteName();
  if (input.empty() || length > input.size()) return 0;
  return packetRoute(op, std::string_view(input.data(), length), publisher, surface,
                     generation, sequence, full);
}

}

#endif
