#include "boundary_policy.h"
#include "classify_policy.h"
#include "backdrop_color.h"
#include "../scene_geometry.h"
#include "../core/scene_slots.h"
#include "../core/scene_client.h"
#include <emscripten/emscripten.h>
#include <algorithm>
#include <utility>
#include <array>
#include <vector>
#include <unordered_map>

extern "C" int peach_paint_visible_read(uint32_t, double, int);
extern "C" double peach_paint_visible_revision();
extern "C" double* peach_scene_bookkeeping_clock();
extern "C" int peach_gradient_layer_count(int);
namespace peach_paint { bool paintClips(int); bool paintHasRadius(int); }
extern "C" void peach_backdrop_group_release(uint32_t group);
extern "C" void peach_paint_capture_set(int slot, int live);
extern "C" int peach_scene_dirty(int slot, int kind, int geometry);
extern "C" int peach_host_edit_boundary(peach_node node, int mutation, int invalidate, int cause);

namespace {
using namespace peach_paint;
using namespace peach_core_scene;
using Rect = std::array<double,4>;
using Result = std::array<double,9>;
Result result;
int passDepth = 0;
std::array<std::unordered_map<int,Result>,2> captures;
Table& table() { return sceneSlots(); }
peach_scene::ScreenGeometry sharedGeometry;
uint64_t membershipVersion = 1;

struct SynthGeomDep {
  int slot = -1;
  int32_t tag = 0;
  int32_t flags = 0;
  int32_t opCount = 0;
  peach_node parentHandle = PEACH_NODE_NONE;
  uint32_t recFlags = 0;
  uint32_t nodeKind = 0;
  uint32_t nodeFlags = 0;
  uint32_t styleFlags = 0;
  uint32_t stylePolicyBits = 0;
  uint64_t styleRev = 0;
  double styleEpoch = 0;
  double selfGen = 0;
  bool checkGeom = false;
  bool checkScroll = false;
  bool checkChildren = false;
  double childrenRev = 0;
  double x = 0, y = 0, w = 0, h = 0;
  double tx = 0, ty = 0, opacity = 1;
  double scrollX = 0, scrollY = 0, zoomScale = 0;
  uint64_t opsHash = 0;
};

struct SynthCacheEntry {
  double clock2 = -1, visRev = -1;
  uint64_t memberVer = 0;
  int policyBits = -1;
  bool valid = false;
  Result value{};
  std::vector<SynthGeomDep> deps;
};

struct BorrowerDep {
  int slot = -1;
  int32_t tag = 0;
  peach_node parentHandle = PEACH_NODE_NONE;
  uint32_t nodeKind = 0;
  uint32_t nodeFlags = 0;
  uint32_t styleFlags = 0;
  uint32_t stylePolicyBits = 0;
  uint64_t styleRev = 0;
  double selfGen = 0;
  bool checkSize = false;
  double w = 0, h = 0, opacity = 1;
};

struct BorrowerCacheEntry {
  double clock2 = -1, visRev = -1;
  uint64_t memberVer = 0;
  bool valid = false;
  bool value = false;
  std::vector<BorrowerDep> deps;
};

struct BelongsDep {
  int slot = -1;
  int32_t tag = 0;
  peach_node parentHandle = PEACH_NODE_NONE;
  peach_node stackingHost = PEACH_NODE_NONE;
};

struct BelongsCacheEntry {
  uint64_t memberVer = 0;
  bool valid = false;
  bool value = false;
  std::vector<BelongsDep> deps;
};

struct BelongsCacheKey {
  int slot;
  int root;
  bool operator==(const BelongsCacheKey&) const = default;
};
struct BelongsCacheHash {
  size_t operator()(const BelongsCacheKey& k) const noexcept {
    return (static_cast<size_t>(static_cast<uint32_t>(k.slot)) * 1315423911u) ^
           static_cast<size_t>(static_cast<uint32_t>(k.root));
  }
};

std::array<std::unordered_map<int, SynthCacheEntry>, 2> synthCache;
std::unordered_map<int, BorrowerCacheEntry> borrowerCache;
std::unordered_map<BelongsCacheKey, BelongsCacheEntry, BelongsCacheHash> belongsCache;

inline int currentPolicyBits() {
  return (policyContext.usesLegacyShadows() ? 1 : 0) |
         (policyContext.elevationShadow ? 2 : 0) |
         (policyContext.dark ? 4 : 0);
}

inline uint64_t hashTransformOps(const double* d, int opCount) {
  uint64_t h = 14695981039346656037ull;
  const int count =
      std::clamp(opCount, 0, peach_scene::kMaxTransformOps) * peach_scene::kTransformOpStride;
  for (int idx = 0; idx < count; ++idx) {
    uint64_t bits = 0;
    const double v = d[peach_scene::kTransformOps + idx];
    const double norm = (v == 0.0) ? 0.0 : v;
    static_assert(sizeof(bits) == sizeof(norm));
    __builtin_memcpy(&bits, &norm, sizeof(bits));
    h ^= bits;
    h *= 1099511628211ull;
  }
  return h;
}

inline bool sameDouble(double a, double b) {
  return a == b || (std::isnan(a) && std::isnan(b));
}

bool recordGeomDep(std::vector<SynthGeomDep>& deps, int slot, bool checkScroll,
                   bool checkChildren, bool& cacheable, bool checkGeom = true) {
  if (!cacheable || slot < 0) return cacheable;
  auto& tbl = table();
  if (static_cast<size_t>(slot) >= tbl.capacity()) {
    cacheable = false;
    return false;
  }
  const auto* rec = tbl.record(tbl.handle(slot));
  if (!rec) {
    cacheable = false;
    return false;
  }
  const int32_t* i = peach_scene::geometryInts(slot);
  const int32_t flags = i[peach_scene::kFlags];
  if (checkGeom && (flags & (peach_scene::kTransformUnbounded | peach_scene::kStickyHeader))) {
    cacheable = false;
    return false;
  }
  for (auto& existing : deps) {
    if (existing.slot == slot) {
      if (checkGeom && !existing.checkGeom) {
        const double* d = peach_scene::geometryDoubles(slot);
        existing.checkGeom = true;
        existing.flags = flags;
        existing.opCount = i[peach_scene::kOpCount];
        existing.x = d[peach_scene::kX];
        existing.y = d[peach_scene::kY];
        existing.w = d[peach_scene::kWidth];
        existing.h = d[peach_scene::kHeight];
        existing.tx = d[peach_scene::kTranslateX];
        existing.ty = d[peach_scene::kTranslateY];
        existing.opacity = d[peach_scene::kOpacity];
        if (existing.opCount > 0) existing.opsHash = hashTransformOps(d, existing.opCount);
      }
      if (checkScroll && !existing.checkScroll) {
        const double* d = peach_scene::geometryDoubles(slot);
        existing.checkScroll = true;
        existing.scrollX = d[peach_scene::kScrollX];
        existing.scrollY = d[peach_scene::kScrollY];
        existing.zoomScale = d[peach_scene::kZoomScale];
      }
      if (checkChildren && !existing.checkChildren) {
        existing.checkChildren = true;
        existing.childrenRev = rec->childrenRevision;
      }
      return true;
    }
  }
  const double* d = peach_scene::geometryDoubles(slot);
  const auto& nf = nodeFacts(slot);
  const auto& sf = styleFacts(slot);
  const int32_t opCount = i[peach_scene::kOpCount];
  SynthGeomDep dep;
  dep.slot = slot;
  dep.tag = i[peach_scene::kTag];
  dep.flags = flags;
  dep.opCount = opCount;
  dep.parentHandle = rec->parent;
  dep.recFlags = rec->flags;
  dep.nodeKind = nf.kind;
  dep.nodeFlags = nf.flags;
  dep.styleFlags = sf.flags;
  dep.stylePolicyBits = sf.policyBits;
  dep.styleRev = sf.revision;
  dep.styleEpoch = rec->values[kStyleEpoch];
  dep.selfGen = d[peach_scene::kSelfGen];
  dep.checkGeom = checkGeom;
  dep.checkScroll = checkScroll;
  dep.checkChildren = checkChildren;
  if (checkChildren) dep.childrenRev = rec->childrenRevision;
  if (checkGeom) {
    dep.x = d[peach_scene::kX];
    dep.y = d[peach_scene::kY];
    dep.w = d[peach_scene::kWidth];
    dep.h = d[peach_scene::kHeight];
    dep.tx = d[peach_scene::kTranslateX];
    dep.ty = d[peach_scene::kTranslateY];
    dep.opacity = d[peach_scene::kOpacity];
    if (opCount > 0) dep.opsHash = hashTransformOps(d, opCount);
  }
  if (checkScroll) {
    dep.scrollX = d[peach_scene::kScrollX];
    dep.scrollY = d[peach_scene::kScrollY];
    dep.zoomScale = d[peach_scene::kZoomScale];
  }
  deps.push_back(dep);
  return true;
}

void recordQuadChainDeps(std::vector<SynthGeomDep>& deps, int slot, bool& cacheable) {
  if (!cacheable || slot < 0) return;
  if (!recordGeomDep(deps, slot, false, false, cacheable)) return;
  if (peach_scene::geometryInts(slot)[peach_scene::kFlags] & peach_scene::kPortalView) return;
  for (int at = peach_scene::geometryInts(slot)[peach_scene::kParent], steps = 0;
       at >= 0 && steps < 512; ++steps) {
    const int32_t flags = peach_scene::geometryInts(at)[peach_scene::kFlags];
    const bool portal = (flags & peach_scene::kPortalView) != 0;
    if (!recordGeomDep(deps, at, !portal, false, cacheable)) return;
    if (portal) break;
    at = peach_scene::geometryInts(at)[peach_scene::kParent];
  }
}

bool geomDepsMatch(const std::vector<SynthGeomDep>& deps) {
  auto& tbl = table();
  const size_t cap = tbl.capacity();
  for (const auto& dep : deps) {
    if (dep.slot < 0 || static_cast<size_t>(dep.slot) >= cap) return false;
    const auto* rec = tbl.record(tbl.handle(dep.slot));
    if (!rec || rec->parent != dep.parentHandle || rec->flags != dep.recFlags ||
        rec->values[kStyleEpoch] != dep.styleEpoch)
      return false;
    if (dep.checkChildren && rec->childrenRevision != dep.childrenRev) return false;
    const int32_t* i = peach_scene::geometryInts(dep.slot);
    if (i[peach_scene::kTag] != dep.tag) return false;
    const auto& nf = nodeFacts(dep.slot);
    const auto& sf = styleFacts(dep.slot);
    if (nf.kind != dep.nodeKind || nf.flags != dep.nodeFlags ||
        sf.revision != dep.styleRev || sf.flags != dep.styleFlags ||
        sf.policyBits != dep.stylePolicyBits)
      return false;
    const double* d = peach_scene::geometryDoubles(dep.slot);
    if (d[peach_scene::kSelfGen] != dep.selfGen) return false;
    if (dep.checkGeom) {
      if (i[peach_scene::kFlags] != dep.flags || i[peach_scene::kOpCount] != dep.opCount)
        return false;
      if (!sameDouble(d[peach_scene::kX], dep.x) || !sameDouble(d[peach_scene::kY], dep.y) ||
          !sameDouble(d[peach_scene::kWidth], dep.w) || !sameDouble(d[peach_scene::kHeight], dep.h) ||
          !sameDouble(d[peach_scene::kTranslateX], dep.tx) ||
          !sameDouble(d[peach_scene::kTranslateY], dep.ty) ||
          !sameDouble(d[peach_scene::kOpacity], dep.opacity))
        return false;
      if (dep.opCount > 0 && hashTransformOps(d, dep.opCount) != dep.opsHash) return false;
    }
    if (dep.checkScroll &&
        (!sameDouble(d[peach_scene::kScrollX], dep.scrollX) ||
         !sameDouble(d[peach_scene::kScrollY], dep.scrollY) ||
         !sameDouble(d[peach_scene::kZoomScale], dep.zoomScale)))
      return false;
  }
  return true;
}

bool borrowerDepsMatch(const std::vector<BorrowerDep>& deps) {
  auto& tbl = table();
  const size_t cap = tbl.capacity();
  for (const auto& dep : deps) {
    if (dep.slot < 0 || static_cast<size_t>(dep.slot) >= cap) return false;
    const auto* rec = tbl.record(tbl.handle(dep.slot));
    if (!rec || rec->parent != dep.parentHandle) return false;
    const int32_t* i = peach_scene::geometryInts(dep.slot);
    if (i[peach_scene::kTag] != dep.tag) return false;
    const auto& nf = nodeFacts(dep.slot);
    const auto& sf = styleFacts(dep.slot);
    if (nf.kind != dep.nodeKind || nf.flags != dep.nodeFlags ||
        sf.revision != dep.styleRev || sf.flags != dep.styleFlags ||
        sf.policyBits != dep.stylePolicyBits)
      return false;
    const double* d = peach_scene::geometryDoubles(dep.slot);
    if (d[peach_scene::kSelfGen] != dep.selfGen ||
        !sameDouble(d[peach_scene::kOpacity], dep.opacity))
      return false;
    if (dep.checkSize &&
        (!sameDouble(d[peach_scene::kWidth], dep.w) || !sameDouble(d[peach_scene::kHeight], dep.h)))
      return false;
  }
  return true;
}

bool belongsDepsMatch(const std::vector<BelongsDep>& deps) {
  auto& tbl = table();
  const size_t cap = tbl.capacity();
  for (const auto& dep : deps) {
    if (dep.slot < 0 || static_cast<size_t>(dep.slot) >= cap) return false;
    const auto* rec = tbl.record(tbl.handle(dep.slot));
    if (!rec || rec->parent != dep.parentHandle || rec->stacking.host != dep.stackingHost)
      return false;
    if (peach_scene::geometryInts(dep.slot)[peach_scene::kTag] != dep.tag) return false;
  }
  return true;
}

const NodeRecord* record(int slot) {
  return slot < 0 || static_cast<size_t>(slot) >= table().capacity() ? nullptr :
    table().record(table().handle(slot));
}
int parent(int slot) { const auto* r = record(slot); return r ? table().resolve(r->parent) : -1; }
struct Membership {
  int capture = 0, borrow = 0;
  bool live = false;
};
struct Group {
  std::vector<int> capturers, borrowers;
};
std::unordered_map<int, Membership> membership;
std::unordered_map<int, Group> groups;
std::vector<double> capturerSlots;

void changeCapture(int slot, Membership& state, bool live) {
  peach_paint_capture_set(slot, live);
  if (state.live == live) return;
  state.live = live;
  const bool dirty = peach_scene_dirty(slot, 1, 0);
#ifndef PEACH_CORE_ABI
  if (dirty) peach_scene_client::yieldFrame();
#else
  (void)dirty;
#endif
  peach_host_edit_boundary(table().handle(slot), 0, 1, 0);
}

void updateGroup(int group, int slot, bool capture, bool join) {
  if (!group) return;
  auto& members = groups[group];
  auto& slots = capture ? members.capturers : members.borrowers;
  if (join) slots.push_back(slot);
  else {
    std::erase(slots, slot);
    if (members.capturers.empty() && members.borrowers.empty()) {
      groups.erase(group);
      borrowerCache.erase(group);
      peach_backdrop_group_release(group);
    }
  }
}

bool visibleAnimation(int slot) {
  const auto& n=nodeFacts(slot);
  return peach_paint_visible_read(n.surface,n.generation,n.tag);
}
bool hidden(int slot) {
  return (nodeFacts(slot).flags & kNodeHidden) || sourceHidden(slot) ||
    policyText(policyStyle(slot,"display"),"none");
}
bool transparent(int slot) {
  const auto& sf = styleFacts(slot);
  return policyNumber(slot,peach_scene::kOpacity)<=0 &&
    !(sf.flags & kOpacityLane) && !(sf.policyBits & kPolicyOpacityDriven) && !visibleAnimation(slot);
}
double scalar(int slot, const char* name, double fallback) {
  const auto& value=policyStyle(slot,name);
  return value.kind==kNull || value.kind==kUndefined ? fallback : value.numericValue();
}
int host(int slot) {
  const auto& group=policyStyle(slot,"_backdropGroupCapture");
  for (int at=parent(slot); at>=0; at=parent(at)) {
    const auto& named=policyStyle(at,"_backdropGroupHost");
    if (group.kind==named.kind && (group.kind==kString ? group.text==named.text :
        group.kind==kNumber || group.kind==kBoolean ? group.number==named.number :
        group.kind==kUndefined || group.kind==kNull)) return at;
  }
  return -1;
}
Rect bounds(peach_scene::ScreenGeometry& geometry, int slot, bool local = false,
            double width = 0, double height = 0) {
  const auto quad = local ? geometry.localQuad(slot, width, height) : geometry.quad(slot);
  double left = quad[0].x, top = quad[0].y, right = left, bottom = top;
  for (const auto& point : quad) {
    left = peach_scene::minimum(left, point.x);
    top = peach_scene::minimum(top, point.y);
    right = peach_scene::maximum(right, point.x);
    bottom = peach_scene::maximum(bottom, point.y);
  }
  return {left, top, right - left, bottom - top};
}
bool borrower(int slot, std::vector<BorrowerDep>* deps = nullptr, bool* cacheable = nullptr) {
  const auto* rec = record(slot);
  if (!rec) {
    if (cacheable) *cacheable = false;
    return false;
  }
  if (deps) {
    const int32_t* i = peach_scene::geometryInts(slot);
    const double* d = peach_scene::geometryDoubles(slot);
    const auto& nf = nodeFacts(slot);
    const auto& sf = styleFacts(slot);
    deps->push_back({slot, i[peach_scene::kTag], rec->parent, nf.kind, nf.flags, sf.flags,
                     sf.policyBits, sf.revision, d[peach_scene::kSelfGen], true,
                     d[peach_scene::kWidth], d[peach_scene::kHeight], d[peach_scene::kOpacity]});
  }
  if (!(policyNumber(slot,peach_scene::kWidth)>0) ||
      !(policyNumber(slot,peach_scene::kHeight)>0)) return false;
  for (int at=slot; at>=0; at=parent(at)) {
    if (deps && at != slot) {
      const auto* arec = record(at);
      if (!arec) {
        if (cacheable) *cacheable = false;
        return false;
      }
      const int32_t* i = peach_scene::geometryInts(at);
      const double* d = peach_scene::geometryDoubles(at);
      const auto& nf = nodeFacts(at);
      const auto& sf = styleFacts(at);
      deps->push_back({at, i[peach_scene::kTag], arec->parent, nf.kind, nf.flags, sf.flags,
                       sf.policyBits, sf.revision, d[peach_scene::kSelfGen], false,
                       0, 0, d[peach_scene::kOpacity]});
    }
    if (hidden(at) || transparent(at)) return false;
    if (parent(at)<0 && !policyKind(at,"root")) return false;
  }
  return true;
}
bool hasBorrower(int groupId, const Group& group) {
  const double clock2 = peach_scene_bookkeeping_clock()[2];
  const double visRev = peach_paint_visible_revision();
  auto& entry = borrowerCache[groupId];
  if (entry.valid && entry.clock2 == clock2 && entry.visRev == visRev &&
      entry.memberVer == membershipVersion && borrowerDepsMatch(entry.deps)) {
    return entry.value;
  }
  entry.deps.clear();
  bool cacheable = true;
  bool found = false;
  for (const int slot : group.borrowers) {
    if (borrower(slot, &entry.deps, &cacheable)) {
      found = true;
      break;
    }
  }
  entry.valid = cacheable;
  if (cacheable) {
    entry.clock2 = clock2;
    entry.visRev = visRev;
    entry.memberVer = membershipVersion;
    entry.value = found;
  } else {
    entry.deps.clear();
  }
  return found;
}

Result sampleCapture(int slot, bool pixels);

bool needsLiveCapture(int slot, int group) {
  const auto found = groups.find(group);
  if (found == groups.end() || !hasBorrower(group, found->second)) return false;
  return !sampleCapture(slot, false)[0];
}

bool belongsToRoot(int slot, int root) {
  const BelongsCacheKey key{slot, root};
  auto& entry = belongsCache[key];
  if (entry.valid && entry.memberVer == membershipVersion && belongsDepsMatch(entry.deps)) {
    return entry.value;
  }
  entry.deps.clear();
  bool cacheable = true;
  bool under = false;
  for (int at = slot; at >= 0;) {
    if (at == root) { under = true; break; }
    const auto* node = record(at);
    if (!node) { cacheable = false; break; }
    entry.deps.push_back({at, peach_scene::geometryInts(at)[peach_scene::kTag], node->parent,
                          node->stacking.host});
    const int host = table().resolve(node->stacking.host);
    at = host >= 0 ? host : parent(at);
  }
  entry.valid = cacheable;
  if (cacheable) {
    entry.memberVer = membershipVersion;
    entry.value = under;
  } else {
    entry.deps.clear();
  }
  return under;
}

// one opaque color over the whole capture, drawn by this box or the only child it holds
template <class Deps>
bool solidPage(peach_scene::ScreenGeometry& geometry, Deps& deps, int at, const Rect& capture,
               float (&color)[4], bool& cacheable) {
  for (int depth=0; at>=0 && depth<4; ++depth) {
    recordGeomDep(deps, at, false, true, cacheable, true);
    recordQuadChainDeps(deps, at, cacheable);
    if (policyNumber(at,peach_scene::kOpacity)<0.999 || (styleFacts(at).flags & kOpacityLane) ||
        (styleFacts(at).policyBits & kPolicyOpacityDriven) || visibleAnimation(at) || paintHasRadius(at) ||
        peach_gradient_layer_count(at)>0 ||
        !peach_style_store::boxPaintsAtMostFill(at,at,at,at,at,policyContext.dark?32:0)) return false;
    const auto box=bounds(geometry,at);
    if (!(box[0]<=capture[0]+0.5 && box[1]<=capture[1]+0.5 && box[0]+box[2]>=capture[0]+capture[2]-0.5 &&
          box[1]+box[3]>=capture[1]+capture[3]-0.5)) return false;
    const auto& children=record(at)->children;
    const auto paint=peach_style_store::borderBox(at, policyContext.dark);
    if (children.empty()) {
      if (paint.fill[3]<0.999) return false;
      std::copy_n(paint.fill,4,color);
      return true;
    }
    if (paint.fill[3]>0.001 || children.size()!=1) return false;
    at=table().resolve(children.front());
  }
  return false;
}

Result synthesize(int slot, bool pixels) {
  const double clock2 = peach_scene_bookkeeping_clock()[2];
  const double visRev = peach_paint_visible_revision();
  const int pBits = currentPolicyBits();
  auto& cache = synthCache[pixels ? 1 : 0];
  auto& entry = cache[slot];
  if (entry.valid && entry.clock2 == clock2 && entry.visRev == visRev &&
      entry.policyBits == pBits && entry.memberVer == membershipVersion &&
      geomDepsMatch(entry.deps)) {
    return entry.value;
  }
  entry.valid = false;
  entry.deps.clear();
  bool cacheable = true;
  const auto finish = [&](const Result& out) -> Result {
    if (cacheable) {
      entry.clock2 = clock2;
      entry.visRev = visRev;
      entry.policyBits = pBits;
      entry.memberVer = membershipVersion;
      entry.value = out;
      entry.valid = true;
    } else {
      entry.deps.clear();
    }
    return out;
  };
  sharedGeometry.reset();
  peach_scene::ScreenGeometry& geometry = sharedGeometry;
  Result out{};
  recordGeomDep(entry.deps, slot, false, false, cacheable);
  if (!policyKind(slot,"scrollview") || !(styleFacts(slot).policyBits & kPolicyBackdropGroupCapture)) return finish(out);
  const int screen=host(slot);
  if (screen<0) {
    for (int at = parent(slot); at >= 0; at = parent(at))
      recordGeomDep(entry.deps, at, false, false, cacheable);
    return finish(out);
  }
  recordGeomDep(entry.deps, screen, false, false, cacheable);
  const double height=scalar(slot,"_backdropGroupCaptureHeight",policyNumber(slot,peach_scene::kHeight));
  const double width=policyNumber(screen,peach_scene::kWidth);
  if (!(height>0) || !(width>0)) return finish(out);
  recordQuadChainDeps(entry.deps, screen, cacheable);
  const auto capture=bounds(geometry,screen,true,width,height);
  bool opaque=false, reached=false;
  for (int at=slot; at>=0; at=parent(at)) {
    recordGeomDep(entry.deps, at, false, false, cacheable);
    if (policyNumber(at,peach_scene::kOpacity)<0.999 || (styleFacts(at).flags & kOpacityLane) ||
        (styleFacts(at).policyBits & kPolicyOpacityDriven) || visibleAnimation(at)) return finish({});
    const bool clips=paintClips(at);
    const int flags=(clips?1:0) | (policyContext.usesLegacyShadows()?8:0) |
      (policyContext.elevationShadow?16:0) | (policyContext.dark?32:0);
    if (!peach_style_store::boxPaintsAtMostFill(at,at,at,at,at,flags) ||
        peach_gradient_layer_count(at)>0 || policyStyle(at,"_plusVibrancy").truthy() ||
        policyStyle(at,"_legacyVibrancy").truthy()) return finish({});
    recordQuadChainDeps(entry.deps, at, cacheable);
    const auto box=bounds(geometry,at);
    const bool radius=paintHasRadius(at);
    const bool contains=box[0]<=capture[0]+0.5 && box[1]<=capture[1]+0.5 &&
      box[0]+box[2]>=capture[0]+capture[2]-0.5 && box[1]+box[3]>=capture[1]+capture[3]-0.5;
    if (clips && (!contains || radius)) return finish({});
    if (!opaque) {
      const auto& bg=policyStyle(at,"backgroundColor");
      if (!policyText(bg,"transparent")) {
        float color[4] = {};
        if (bg.kind == kString) {
          if (!peach_style_store::parseCssColor(bg.text, color) &&
              !peach_backdrop::normalizedColor(bg.text, color))
            return finish({});
        } else if (bg.kind == kNumber) {
          const uint32_t value = peach_style_policy::unsignedColor(bg.number);
          color[0] = float((value >> 16) & 255) / 255;
          color[1] = float((value >> 8) & 255) / 255;
          color[2] = float(value & 255) / 255;
          color[3] = float(value >> 24) / 255;
        } else {
          // a native view's color has no text
          const auto box = peach_style_store::borderBox(at, policyContext.dark);
          std::copy_n(box.fill, 4, color);
        }
        if (color[3]>0.001) {
          if (color[3]<0.999 || !contains || radius) return finish({});
          std::copy_n(color,4,out.begin()+5);
          opaque=true;
        }
      }
    }
    if (at==screen) reached=true;
    if (reached && opaque) break;
    const int above=parent(at);
    if (!opaque && above>=0) {
      recordGeomDep(entry.deps, above, false, true, cacheable);
      const double z=scalar(at,"zIndex",0);
      bool before=true;
      // where the last solid page and the last other content under this one paint
      std::pair<double,int> page{-1e300,-1}, content=page;
      int order=0;
      for (const auto child:record(above)->children) {
        ++order;
        const int sibling=table().resolve(child);
        if (sibling==at) { before=false; continue; }
        if (sibling<0) continue;
        recordGeomDep(entry.deps, sibling, false, false, cacheable, false);
        if ((record(sibling)->flags & kFragmentRecord) ||
            policyKind(sibling,"portal-view") || hidden(sibling)) continue;
        const double siblingZ=scalar(sibling,"zIndex",0);
        if (!(siblingZ<z || (siblingZ==z && before))) continue;
        recordGeomDep(entry.deps, sibling, false, false, cacheable, true);
        if (transparent(sibling) ||
            policyNumber(sibling,peach_scene::kWidth)<=0 || policyNumber(sibling,peach_scene::kHeight)<=0) continue;
        recordQuadChainDeps(entry.deps, sibling, cacheable);
        const auto box=bounds(geometry,sibling);
        if (!(box[0]<capture[0]+capture[2]-0.5 && box[0]+box[2]>capture[0]+0.5 &&
              box[1]<capture[1]+capture[3]-0.5 && box[1]+box[3]>capture[1]+0.5)) continue;
        if (policyTrue(policyStyle(sibling,"_layoutOnly")) && record(sibling)->children.empty()) {
          recordGeomDep(entry.deps, sibling, false, true, cacheable);
          continue;
        }
        const std::pair<double,int> place{siblingZ,order};
        // a color set behind a scroll view is a view of its own
        float color[4];
        if (solidPage(geometry, entry.deps, sibling, capture, color, cacheable)) {
          if (place > page) { page=place; std::copy_n(color,4,out.begin()+5); }
        } else if (place > content) content=place;
      }
      if (content > page) return finish({});
      opaque=page.second >= 0;
    }
  }
  if (reached && opaque) { out[0]=1; std::copy(capture.begin(),capture.end(),out.begin()+1); }
  return finish(out);
}

Result sampleCapture(int slot, bool pixels) {
  if (!passDepth) return synthesize(slot, pixels);
  auto& cache = captures[pixels];
  const auto found = cache.find(slot);
  if (found != cache.end()) return found->second;
  return cache.emplace(slot, synthesize(slot, pixels)).first->second;
}

int groupName(const PaintValue& value) {
  if (value.kind != kString || value.text.empty()) return 0;
  const auto [entry, added] = paintNames.try_emplace(value.text, paintStrings.size());
  if (added) paintStrings.push_back(entry->first);
  return entry->second;
}

void updateMembership(int slot, int capture, int borrow) {
  if (membership.empty() && !capture && !borrow) return;
  auto found = membership.find(slot);
  if (found == membership.end() && !capture && !borrow) return;
  auto& state = membership[slot];
  if (capture != state.capture) {
    updateGroup(capture, slot, true, true);
    updateGroup(state.capture, slot, true, false);
  }
  if (borrow != state.borrow) {
    updateGroup(borrow, slot, false, true);
    updateGroup(state.borrow, slot, false, false);
  }
  if (!capture && state.live) changeCapture(slot, state, false);
  state.capture = capture;
  state.borrow = borrow;
  for (auto& cache : captures) cache.erase(slot);
  for (auto& cache : synthCache) cache.erase(slot);
  ++membershipVersion;
  if (!capture && !borrow) {
    membership.erase(slot);
  }
}
}

extern "C" bool peach_backdrop_live_under(int root) {
  for (const auto& [slot, state] : membership)
    if (state.live && belongsToRoot(slot, root)) return true;
  return false;
}

extern "C" int peach_backdrop_membership_has_any() { return !membership.empty(); }

extern "C" void peach_backdrop_membership(int slot, bool retire) {
  if (retire) {
    updateMembership(slot, 0, 0);
    return;
  }
  updateMembership(slot, groupName(policyStyle(slot, "_backdropGroupCapture")),
      groupName(policyStyle(slot, "_uiBlurMaterial").get("variableBlur").get("backdropGroup")));
}

extern "C" const double* peach_backdrop_band(int slot, double height) {
  const int screen = host(slot);
  if (screen < 0) return nullptr;
  sharedGeometry.reset();
  const auto rect = bounds(sharedGeometry, screen, true, policyNumber(screen, peach_scene::kWidth),
                           scalar(slot, "_backdropGroupCaptureHeight", height));
  static double out[4];
  out[0] = rect[0];
  out[1] = rect[1];
  out[2] = rect[0] + rect[2];
  out[3] = rect[1] + rect[3];
  return out;
}

extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_backdrop_policy(int operation, int slot,
    double query, int kit, double dpr, double width, double surfaceHeight) {
  result={};
  if (operation==6) {
    for (const auto& [group, members] : groups) {
      if (members.capturers.empty()) continue;
      bool anyUnderRoot = false;
      for (const int capturer : members.capturers) {
        if (belongsToRoot(capturer, slot)) { anyUnderRoot = true; break; }
      }
      if (!anyUnderRoot) continue;
      const bool active = hasBorrower(group, members);
      for (const int capturer : members.capturers) {
        if (!belongsToRoot(capturer, slot)) continue;
        const bool live = active && !sampleCapture(capturer, false)[0];
        auto& state = membership.at(capturer);
        if (state.live != live) changeCapture(capturer, state, live);
      }
    }
  } else if (operation==7) {
    result[0] = needsLiveCapture(slot, query);
  } else if (operation==8) {
    const auto found = groups.find(slot);
    Result sample{};
    if (found != groups.end())
      for (const int capturer : found->second.capturers) {
        sample = sampleCapture(capturer, dpr > 0);
        if (sample[0]) break;
      }
    result = sample;
  } else if (operation==9) {
    const auto found = groups.find(slot);
    capturerSlots.assign(1, 0);
    if (found != groups.end()) {
      capturerSlots[0] = found->second.capturers.size();
      capturerSlots.insert(capturerSlots.end(), found->second.capturers.begin(),
                           found->second.capturers.end());
    }
    return capturerSlots.data();
  } else if (operation==3) {
    if (slot) { if (!passDepth++) for (auto& cache:captures) cache.clear(); }
    else if (!--passDepth) for (auto& cache:captures) cache.clear();
  }
  if (operation==8 && dpr > 0 && result[0]) {
    const auto points=result;
    result[1]=peach_scene::maximum(0,std::floor(points[1]*dpr));
    result[2]=peach_scene::maximum(0,std::floor(points[2]*dpr));
    result[3]=peach_scene::minimum(width,std::ceil((points[1]+points[3])*dpr));
    result[4]=peach_scene::minimum(surfaceHeight,std::ceil((points[2]+points[4])*dpr));
  }
  return result.data();
}

extern "C" int peach_paint_mount_parent(int slot) {
  const auto* node = record(slot);
  if (!node) return -1;
  const auto host = table().resolve(node->stacking.host);
  return host >= 0 ? host : table().resolve(node->parent);
}

extern "C" int peach_paint_authored_parent(int slot) {
  return parent(slot);
}

extern "C" int peach_backdrop_group_sample(int slot, double dpr, int width, int height,
                                           double* out) {
  const auto member = membership.find(slot);
  if (member == membership.end() || !member->second.borrow) return 0;
  const double* sample = peach_backdrop_policy(8, member->second.borrow, 0, 0, dpr, width, height);
  if (!sample[0]) return 0;
  std::copy_n(sample + 1, 8, out);
  return 1;
}
