#ifndef PEACH_PAINT_GLASS_FACTS_H_
#define PEACH_PAINT_GLASS_FACTS_H_

#include "paint_facts.h"
#include "glass_cover.h"
#include "walk_order.h"
#include "../scene_table.h"
#include "../core/js_math.h"
#include "../core/style/effect_style.h"
#include <array>

namespace peach_paint {

inline const PaintValue& paintStyleValue(int slot, uint32_t field) {
    static const PaintValue empty;
    const auto* key = styleFacts(slot).key(field);
    return key ? key->value : empty;
}

inline bool glassAnimatedDescendants(int slot) {
    using namespace peach_scene;
    const auto integers = [](int node) { return scene_integers + node * kI32Stride; };
    for (int child = integers(slot)[kFirstChild]; child >= 0;
         child = integers(child)[kNextSibling]) {
        if (integers(child)[kTextRole] == kTextFragment) continue;
        if ((styleFacts(child).flags & kLiveStyle) ||
            paintStyleValue(child, paintField("__hasAnimatedValue")).truthy() ||
            glassAnimatedDescendants(child)) return true;
    }
    return false;
}

inline bool glassVisibleInteraction(int slot) {
    using namespace peach_scene;
    const auto integers = [](int node) { return scene_integers + node * kI32Stride; };
    for (int child = integers(slot)[kFirstChild]; child >= 0;
         child = integers(child)[kNextSibling]) {
        if (integers(child)[kTextRole] == kTextFragment) continue;
        const auto& interaction = paintStyleValue(child, paintField("_glassInteractionLayer"));
        if (interaction.kind == kBoolean && interaction.number == 1 &&
            scene_doubles[child * kF64Stride + kOpacity] != 0) return true;
    }
    return false;
}

inline const std::vector<RootGlassCover>& rootGlassCoversFor(int root, AppPortalOrder* portalOut = nullptr) {
    static const std::vector<RootGlassCover> empty;
    if (glassCoverSlots.empty()) {
        if (portalOut) *portalOut = {};
        return empty;
    }
    using namespace peach_scene;
    const AppPortalOrder portals = appPortalOrder(root);
    if (portalOut) *portalOut = portals;
    auto& cache = rootGlassCovers[root];
    if (cache.coverGen == glassCoverGeneration &&
        cache.parentGen == peach_scene::parentWriteRevision &&
        cache.portalRev == portals.revision)
        return cache.covers;
    cache.covers.clear();
    const auto parent = [](int node) { return scene_integers[node * kI32Stride + kParent]; };
    const auto portalIndexOf = [&](int slot) -> int {
        if (!portals.slotToRow || portals.slotToRow->empty()) return -1;
        const auto found = portals.slotToRow->find(slot);
        return found == portals.slotToRow->end() ? -1 : found->second;
    };
    for (const int coverSlot : glassCoverSlots) {
        const auto& own = nodeProps(coverSlot).get("__peachCoversGlass");
        if (!validGlassCoverValue(own)) continue;
        const int p = parent(coverSlot);
        const bool isFragment = scene_integers[coverSlot * kI32Stride + kTextRole] == kTextFragment;
        int portalIdx = portalIndexOf(coverSlot);
        if (portalIdx < 0 && !isFragment && p >= 0) portalIdx = portalIndexOf(p);
        if (portalIdx >= 0) {
            cache.covers.push_back({-1, portalIdx,
                own.get("from").number, own.get("to").number, own.get("start").number});
            continue;
        }
        int topChild = -1;
        if (p == root) {
            if (!(scene_integers[coverSlot * kI32Stride + kFlags] & kPortalView)) topChild = coverSlot;
        } else if (!isFragment && p >= 0 && parent(p) == root) {
            if (!(scene_integers[p * kI32Stride + kFlags] & kPortalView)) topChild = p;
        }
        if (topChild >= 0) {
            cache.covers.push_back({topChild, -1,
                own.get("from").number, own.get("to").number, own.get("start").number});
        }
    }
    cache.coverGen = glassCoverGeneration;
    cache.parentGen = peach_scene::parentWriteRevision;
    cache.portalRev = portals.revision;
    return cache.covers;
}

inline double coveredGlassFlatteningWithCovers(int slot, int root, double now,
                                               const std::vector<RootGlassCover>& covers,
                                               const std::unordered_map<int, int>* portalRows) {
    if (covers.empty()) return 0;
    using namespace peach_scene;
    const auto parent = [](int node) { return scene_integers[node * kI32Stride + kParent]; };
    int topChild = -1;
    int inside = -3;
    int insideSlot = -1;
    const bool hasPortals = portalRows && !portalRows->empty();
    for (int at = slot; at >= 0; at = parent(at)) {
        if (at != root) topChild = at;
        if (hasPortals) {
            const auto found = portalRows->find(at);
            if (found != portalRows->end() && found->second > inside) {
                inside = found->second;
                insideSlot = at;
            }
        }
        if (at == root) break;
    }
    const bool hasOwner = topChild >= 0 || insideSlot >= 0;
    double ownerZ = topChild >= 0 ? scene_doubles[topChild * kF64Stride + kZIndex] : 0;
    if (insideSlot >= 0) {
        const double portalZ = scene_doubles[insideSlot * kF64Stride + kZIndex];
        ownerZ = topChild >= 0 ? peach_js::max(ownerZ, portalZ) : portalZ;
    }
    double flat = 0;
    for (const auto& cover : covers) {
        if (cover.portalIndex >= 0) {
            if (cover.portalIndex >= inside + 3)
                flat = peach_js::max(flat, glassCoverProgress(cover.from, cover.to, cover.start, now));
            continue;
        }
        if (cover.topChild == topChild) continue;
        if (hasOwner) {
            const double coverZ = scene_doubles[cover.topChild * kF64Stride + kZIndex];
            if (coverZ < ownerZ) continue;
            if (coverZ == ownerZ) {
                if (insideSlot >= 0) continue;
                bool afterTop = false;
                for (int sib = scene_integers[topChild * kI32Stride + kNextSibling]; sib >= 0;
                     sib = scene_integers[sib * kI32Stride + kNextSibling]) {
                    if (sib == cover.topChild) {
                        afterTop = true;
                        break;
                    }
                }
                if (!afterTop) continue;
            }
        }
        flat = peach_js::max(flat, glassCoverProgress(cover.from, cover.to, cover.start, now));
    }
    constexpr double settled = 1.0 / 1024;
    return flat < settled ? 0 : flat > 1 - settled ? 1 : flat;
}

inline double coveredGlassFlattening(int slot, double now) {
    if (glassCoverSlots.empty()) return 0;
    using namespace peach_scene;
    int root = slot;
    while (scene_integers[root * kI32Stride + kParent] >= 0)
        root = scene_integers[root * kI32Stride + kParent];
    AppPortalOrder portals;
    const auto& covers = rootGlassCoversFor(root, &portals);
    return coveredGlassFlatteningWithCovers(slot, root, now, covers, portals.slotToRow);
}

inline bool hasGlassCover(int root) {
    return !rootGlassCoversFor(root).empty();
}

inline bool hasActiveGlassCover(double now) {
    if (glassCoverSlots.empty() || !(now > 0)) return false;
    for (const int coverSlot : glassCoverSlots) {
        const auto& own = nodeProps(coverSlot).get("__peachCoversGlass");
        if (!validGlassCoverValue(own)) continue;
        const double from = own.get("from").number;
        const double to = own.get("to").number;
        const double start = own.get("start").number;
        if (from == to) continue;
        if (now <= start || std::abs(glassCoverProgress(from, to, start, now) - to) >= 1.0 / 2048)
            return true;
    }
    return false;
}

inline void activeGlassCoverSlots(double now, std::vector<int>& out) {
    if (glassCoverSlots.empty() || !(now > 0)) return;
    for (const int coverSlot : glassCoverSlots) {
        const auto& own = nodeProps(coverSlot).get("__peachCoversGlass");
        if (!validGlassCoverValue(own)) continue;
        const double from = own.get("from").number;
        const double to = own.get("to").number;
        const double start = own.get("start").number;
        if (from == to) continue;
        if (now <= start || std::abs(glassCoverProgress(from, to, start, now) - to) >= 1.0 / 2048)
            out.push_back(coverSlot);
    }
}

inline bool glassMemberCurrent(const GlassMemberFacts& member) {
    using namespace peach_scene;
    return member.slot >= 0 && scene_integers[member.slot * kI32Stride + kTag] == member.tag;
}

inline bool glassContentCurrent(const GlassMemberFacts& member, double version) {
    return member.captured && member.revision == member.capturedRevision &&
           member.width == member.capturedWidth && member.height == member.capturedHeight &&
           member.capturedVersion == version && !member.layers &&
           !glassVisibleInteraction(member.slot) && !glassAnimatedDescendants(member.slot);
}

inline void updateGlassState(GlassContainerFacts& record) {
    bool effect = false, stale = false;
    for (const auto& member : record.state.members) {
        if (!glassMemberCurrent(member) ||
            !paintStyleValue(member.slot, paintField("_glassEffectId")).truthy()) continue;
        effect = true;
        stale = stale || !glassContentCurrent(member, record.version);
    }
    record.state.jsPaint = record.morph || record.emptyDraw || record.mixed ||
                          (effect && (record.merged || stale));
    if (!record.initialized) {
        record.previous = record.state;
        record.initialized = true;
    }
}

inline bool glassSameMembers(const GlassStateFacts& a, const GlassStateFacts& b) {
    if (a.members.size() <= 1 && b.members.size() <= 1) return true;
    if (a.members.size() != b.members.size()) return false;
    for (size_t i = 0; i < a.members.size(); ++i) {
        if (a.members[i].key != b.members[i].key) return false;
        for (size_t j = 0; j < a.members[i].geometry.size(); ++j) {
            const double x = a.members[i].geometry[j], y = b.members[i].geometry[j];
            if (x != y && !(std::isnan(x) && std::isnan(y))) return false;
        }
    }
    return true;
}

inline std::vector<int> syncGlassState(int slot) {
    auto& record = glassContainerFacts.at(slot);
    std::vector<int> changed;
    const auto appendMembers = [&changed](const GlassStateFacts& state) {
        for (const auto& member : state.members)
            if (glassMemberCurrent(member)) changed.push_back(member.slot);
    };
    if (record.previous.jsPaint != record.state.jsPaint) {
        changed.push_back(slot);
        appendMembers(record.previous);
        appendMembers(record.state);
    } else if (!record.state.jsPaint && !glassSameMembers(record.previous, record.state)) {
        appendMembers(record.state);
    }
    record.previous = record.state;
    return changed;
}

inline bool sharesGlassBackdrop(int slot) {
    const auto& effect = peach_style_store::effectRecord(slot);
    if (!effect.container || effect.containerUiKit) return effect.containerUiKit;
    const auto found = glassContainerFacts.find(slot);
    return found != glassContainerFacts.end() && found->second.mixed;
}

inline bool glassNeedsJsPaint(int slot) {
    if (peach_style_store::effectRecord(slot).containerUiKit) return true;
    const auto found = glassContainerFacts.find(slot);
    return found != glassContainerFacts.end() && found->second.state.jsPaint;
}

}  // namespace peach_paint

#endif
