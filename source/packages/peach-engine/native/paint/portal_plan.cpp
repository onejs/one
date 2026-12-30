// each surface root's portal plan: where every portal view paints (a named
// host, a native window, or over the app after the root's walk), the order
// they paint in, and the presentation level of each app portal. the walk draws
// a host's hosted portals after its children and an app portal after the
// root, so the plan installs both lists itself. javascript reads the plan
// through one query (src/engine/portals.ts).

#include "boundary_policy.h"
#include "damage.h"
#include "portal_frame.h"
#include "walk_order.h"
#include "../core/scene_ownership.h"
#include "../core/scene_slots.h"
#include "../core/hot_ops.h"
#include <emscripten/emscripten.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifdef PEACH_CORE_ABI
extern "C" int32_t* peach_portal_hosted(int host, int count);
extern "C" int peach_scene_geometry_write(int slot, int kind, double x, double y, double w,
    double h, int animated);
extern "C" int peach_scene_dirty(int slot, int kind, int geometry);
#endif
extern "C" int32_t* peach_portal_over_app(int root, int count, int top);
extern "C" void peach_portal_over_app_finish(int root);
extern "C" int peach_scene_boundary_count();
extern "C" void peach_host_note_invalidation(int edited, int original, int cause);
extern "C" uint32_t peach_paint_intern(const char* bytes, int length);
static int editBoundary(int slot, int mutation, peach_portals::BoundaryEdit mode);
static bool hasClientBoundaries() {
#ifdef PEACH_CORE_ABI
    return false;
#else
    return peach_scene_boundary_count() != 0;
#endif
}
extern "C" int peach_host_edit_boundary_at(int slot, int child, int mutation,
                                            peach_portals::BoundaryEdit mode);
extern "C" int peach_host_edit_baked_at(int slot, int child);
extern "C" void peach_host_note_moved(int slot);

extern "C" const double* peach_scene_absolute_position(int slot, int self, int ignorePresentation);
extern "C" int peach_node_layout_commit(peach_node node, double x, double y, double w, double h,
    int animating);
extern "C" void peach_portal_refresh_host(peach_node host);
extern "C" void peach_portal_preserve_layout(peach_node node);
extern "C" void peach_portal_layout_committed(int changed);

namespace peach_portals {
namespace {

using namespace peach_paint;
using peach_scene::kFirstChild;
using peach_scene::kFlags;
using peach_scene::kNextSibling;
using peach_scene::kTag;

// the presentations over the app that each get a retained base, the topmost
// ones
constexpr int kMaxBases = peach_damage::kMaxLevels - 1;

constexpr int kQueryPlan = 0;
constexpr int kQueryHost = 1;
constexpr int kQueryPublish = 2;
constexpr int kQueryDamage = 3;
constexpr int kQueryDamageOwnCapture = 4;
constexpr int kQueryHostOrder = 5;
constexpr int kQueryGuestPlan = 6;

int parentOf(int slot) { return policyParent(slot); }
int tagOf(int slot) { return policyInteger(slot, kTag); }
bool isPortalView(int slot) { return policyKind(slot, "portal-view"); }
bool isPortalHost(int slot) { return policyKind(slot, "portal-host"); }
const PaintValue& prop(int slot, const char* name) { return nodeProps(slot).get(name); }

// String(value) for the values a host name takes
std::string jsString(const PaintValue& value) {
    switch (value.kind) {
        case kString: return value.text;
        case kBoolean: return value.number ? "true" : "false";
        case kNull: return "null";
        case kUndefined: return "undefined";
        case kNumber: {
            char text[32];
            std::snprintf(text, sizeof text, "%.17g", value.number);
            return text;
        }
        default: return "[object Object]";
    }
}

// One and react-native-teleport keep separate native host registries, so a
// portal only ever lands in a host of its own library
std::string hostKey(bool onePortal, const PaintValue& name) {
    return (onePortal ? "one:" : "teleport:") + jsString(name);
}

// the sibling order a portal paints in: its resolved zIndex, 0 when unset or
// not a number
double zIndexOf(int slot) {
    const PaintValue& z = policyStyle(slot, "zIndex");
    double value = z.kind == kUndefined || z.kind == kObject || z.kind == kOpaqueArray
                       ? policyNumber(slot, peach_scene::kZIndex)
                       : z.numericValue();
    return std::isfinite(value) ? value : 0;
}

// preserve the native host registry's later, measurable host preference
double hostScore(int host) {
    return (policyNumber(host, peach_scene::kWidth) > 0 ||
                    policyNumber(host, peach_scene::kHeight) > 0
                ? 10
                : 0) +
           (policyText(policyStyle(host, "position"), "absolute") ? 1 : 0);
}

bool childPresentsOverApp(int portal) {
    for (int child = policyInteger(portal, kFirstChild); child >= 0;
         child = policyInteger(child, kNextSibling))
        if (!policyRawText(child) && policyTrue(prop(child, "__peachPresentsOverApp")))
            return true;
    return false;
}

// a presentation the system draws over the whole app takes no host, so it
// paints after the app's tree: a modal screen's portal says so itself, and a
// presented menu or popup says so for the portal it sits in. inside a native
// window it keeps its host in that window
bool presentsOverApp(int portal) {
    if (!policyTrue(prop(portal, "presentsOverApp")) && !childPresentsOverApp(portal))
        return false;
    for (int parent = parentOf(portal), steps = 0; parent >= 0 && steps < 512;
         parent = parentOf(parent), ++steps)
        if (isPortalView(parent) && policyTrue(prop(parent, "nativeWindow"))) return false;
    return true;
}

struct WindowPresentation {
    int target = -1;  // 0 app-window, 1 keyboard-window
    double order = 0;
};

WindowPresentation windowPresentation(int portal) {
    const PaintValue& value = prop(portal, "nativeWindowPresentation");
    WindowPresentation presentation;
    if (value.kind != kObject) return presentation;
    const PaintValue& target = value.get("target");
    const PaintValue& order = value.get("order");
    if (order.kind != kNumber || !std::isfinite(order.number)) return presentation;
    if (policyText(target, "app-window")) presentation.target = 0;
    else if (policyText(target, "keyboard-window")) presentation.target = 1;
    presentation.order = order.number;
    return presentation;
}

struct Destination {
    int host = -1, window = -1;
};

struct Published {
    int tag = -1;
    std::vector<int32_t> portals;
};

struct RootPlan {
    // the index: portal views and named hosts in document order, while the
    // tree holds
    double treeVersion = NAN;
    // native links commit after the tree version moves, so the index also
    // holds only while no commit relinked or released a node
    uint64_t topologyRevision = 0;
    std::vector<int> portals;
    std::map<std::string, std::vector<int>> hosts;
    // each host key's chosen host while hosts keep their frames and styles
    double chosenLayoutVersion = NAN, chosenResultVersion = NAN;
    std::unordered_map<std::string, int> chosen;
    // the plan, while the layout holds or its inputs read the same
    bool planned = false;
    double planLayoutVersion = NAN;
    std::vector<double> inputs;
    double revision = 0;
    std::vector<double> buffer;
    std::vector<double> guestPlan;
    std::unordered_map<int, Destination> destinations;
    FramePlan frame;
    std::vector<std::pair<int, std::vector<int32_t>>> hosted;
    // the hosted lists and plan revision the walk was given
    double publishedRevision = -1;
    std::map<int, Published> published;
};

std::unordered_map<int, RootPlan> plans;
// roots whose plan changed since the compositor last took them
std::vector<int> changedRoots;
void noteChanged(int root) {
    if (std::find(changedRoots.begin(), changedRoots.end(), root) == changedRoots.end())
        changedRoots.push_back(root);
}
// each app portal's presentation level in its root's last plan, as tag and
// level: damage arrives between plans
std::unordered_map<int, std::pair<int, int>> portalLevels;
double planRevision = 0;
std::vector<double> output;

int rootOf(int slot) {
    for (int steps = 0; steps < 512; ++steps) {
        const int parent = parentOf(slot);
        if (parent < 0) break;
        slot = parent;
    }
    return slot;
}

void collect(int root, RootPlan& plan) {
    if (livePortalSlotCount == 0 || root < 0) return;
    const int32_t* ints = peach_scene::scene_integers;
    if (!ints) return;
    const PaintNodeFacts* facts = paintNodeFacts.data();
    const size_t factsSize = paintNodeFacts.size();
    constexpr uint32_t kPortalViewField = paintField("portal-view");
    constexpr uint32_t kPortalHostField = paintField("portal-host");
    static std::vector<int> stack;
    stack.clear();
    stack.push_back(root);
    const size_t maxVisits = std::max<size_t>(factsSize * 2, 4096);
    for (size_t visits = 0; !stack.empty() && visits < maxVisits; ++visits) {
        const int slot = stack.back();
        stack.pop_back();
        if (slot < 0) continue;
        const int32_t* row = ints + slot * peach_scene::kI32Stride;
        // a node released inside an open topology batch keeps its sibling links
        // until the batch commits, but its tag clears at once
        if (row[kTag] < 0) continue;
        if (static_cast<size_t>(slot) < factsSize) {
            const uint32_t kind = facts[slot].kind;
            if (kind == kPortalViewField) {
                plan.portals.push_back(slot);
            } else if (kind == kPortalHostField) {
                const PaintValue& name = prop(slot, "name");
                if (name.kind == kString)
                    plan.hosts[hostKey(policyTrue(prop(slot, "onePortal")), name)].push_back(slot);
            }
        }
        const size_t base = stack.size();
        for (int child = row[kFirstChild], sibs = 0;
             child >= 0 && sibs < static_cast<int>(maxVisits);
             child = ints[child * peach_scene::kI32Stride + kNextSibling], ++sibs) {
            if (ints[child * peach_scene::kI32Stride + peach_scene::kTextRole] !=
                peach_scene::kTextFragment)
                stack.push_back(child);
        }
        if (stack.size() - base > 1)
            std::reverse(stack.begin() + static_cast<ptrdiff_t>(base), stack.end());
    }
}

RootPlan& indexed(int root, double treeVersion) {
    RootPlan& plan = plans[root];
    const uint64_t topology = peach_core_scene::topologyRevision();
    if (plan.treeVersion == treeVersion && plan.topologyRevision == topology) return plan;
    plan.topologyRevision = topology;
    plan.treeVersion = treeVersion;
    if (livePortalSlotCount == 0 && plan.portals.empty() && plan.hosts.empty()) {
        return plan;
    }
    const std::vector<int> previous = std::move(plan.portals);
    plan.portals.clear();
    plan.hosts.clear();
    plan.chosen.clear();
    plan.chosenLayoutVersion = plan.chosenResultVersion = NAN;
    plan.planned = false;
    collect(root, plan);
    if (plan.portals != previous) noteChanged(root);
    return plan;
}

// the host a portal view reparents into, or -1 when it renders in place
int findHost(RootPlan& plan, int portal, double layoutVersion, double resultVersion) {
    if (policyTrue(prop(portal, "nativeWindow"))) return -1;
    if (presentsOverApp(portal)) return -1;
    const bool onePortal = policyTrue(prop(portal, "onePortal"));
    const PaintValue& named = prop(portal, "hostName");
    static const PaintValue root = [] {
        PaintValue value;
        value.kind = kString;
        value.text = "root";
        return value;
    }();
    const PaintValue& hostName = onePortal || named.truthy() ? named : root;
    if (hostName.kind == kNull || hostName.kind == kUndefined) return -1;
    if (plan.chosenLayoutVersion != layoutVersion || plan.chosenResultVersion != resultVersion) {
        plan.chosen.clear();
        plan.chosenLayoutVersion = layoutVersion;
        plan.chosenResultVersion = resultVersion;
    }
    const std::string key = hostKey(onePortal, hostName);
    const auto chosen = plan.chosen.find(key);
    if (chosen != plan.chosen.end()) return chosen->second;
    int best = -1;
    double bestScore = -1;
    const auto hosts = plan.hosts.find(key);
    if (hosts != plan.hosts.end()) {
        for (int host : hosts->second) {
            const double score = hostScore(host);
            if (score >= bestScore) {
                best = host;
                bestScore = score;
            }
        }
    }
    plan.chosen[key] = best;
    return best;
}

// the plan's inputs besides the tree, in a fixed order
std::vector<double> planInputs(const RootPlan& plan) {
    std::vector<double> inputs;
    for (int portal : plan.portals) {
        const WindowPresentation presentation = windowPresentation(portal);
        const PaintValue& hostName = prop(portal, "hostName");
        inputs.insert(inputs.end(),
                      {double(policyTrue(prop(portal, "nativeWindow"))),
                       double(policyTrue(prop(portal, "presentsOverApp"))),
                       double(policyTrue(prop(portal, "onePortal"))),
                       double(hostName.kind), double(hostName.truthy()), double(presentation.target),
                       presentation.order, zIndexOf(portal), double(childPresentsOverApp(portal))});
        for (const char c : jsString(hostName)) inputs.push_back(c);
    }
    for (const auto& [key, hosts] : plan.hosts)
        for (int host : hosts) inputs.push_back(hostScore(host));
    return inputs;
}

void build(RootPlan& plan, double layoutVersion, double resultVersion) {
    std::unordered_map<int, Destination>& destinations = plan.destinations;
    destinations.clear();
    std::vector<int> resolving;
    std::function<Destination(int)> resolve = [&](int node) -> Destination {
        const auto existing = destinations.find(node);
        if (existing != destinations.end()) return existing->second;
        if (std::find(resolving.begin(), resolving.end(), node) != resolving.end())
            peach_fatal("cyclic portal host dependency");
        resolving.push_back(node);
        const bool nativeWindow = policyTrue(prop(node, "nativeWindow"));
        Destination destination;
        destination.host = findHost(plan, node, layoutVersion, resultVersion);
        destination.window = nativeWindow ? node : -1;
        // a hosted portal joins its host's window; an unhosted one renders in
        // place and joins the window of the portal it sits inside
        for (int parent = nativeWindow ? -1 : parentOf(destination.host >= 0 ? destination.host : node);
             parent >= 0; parent = parentOf(parent)) {
            if (isPortalView(parent)) {
                destination.window = resolve(parent).window;
                break;
            }
        }
        destinations[node] = destination;
        resolving.pop_back();
        return destination;
    };
    std::vector<int> portals = plan.portals;
    for (int portal : portals) resolve(portal);
    std::unordered_map<int, int> documentOrder;
    for (size_t i = 0; i < plan.portals.size(); i++) documentOrder[plan.portals[i]] = i;
    std::unordered_map<int, std::vector<int>> ancestries;
    for (int node : plan.portals) {
        std::vector<int> chain{node};
        for (int parent = parentOf(node); parent >= 0; parent = parentOf(parent))
            if (isPortalView(parent)) chain.insert(chain.begin(), parent);
        ancestries[node] = std::move(chain);
    }
    const auto byZIndex = [&](int a, int b) {
        const double difference = zIndexOf(a) - zIndexOf(b);
        if (difference != 0) return difference;
        return double(documentOrder[a] - documentOrder[b]);
    };
    // a real portal host reparents its portals, so two portals into the same
    // host are siblings there and zIndex alone orders them. an overlay opened
    // from inside another portal's content is presented on top of it, as the
    // native presentation hierarchy does: order by source-portal ancestry
    // first, then zIndex and document order between unrelated portals
    const auto portalPrecedes = [&](int a, int b) {
        const std::vector<int>& ancestryA = ancestries[a];
        const std::vector<int>& ancestryB = ancestries[b];
        const size_t shared = std::min(ancestryA.size(), ancestryB.size());
        for (size_t depth = 0; depth < shared; depth++)
            if (ancestryA[depth] != ancestryB[depth])
                return byZIndex(ancestryA[depth], ancestryB[depth]) < 0;
        // one ancestry is a prefix of the other: the nested portal paints on top
        return ancestryA.size() < ancestryB.size();
    };
    for (size_t i = 1; i < portals.size(); ++i) {
        const int key = portals[i];
        size_t j = i;
        while (j > 0 && portalPrecedes(key, portals[j - 1])) {
            portals[j] = portals[j - 1];
            --j;
        }
        portals[j] = key;
    }
    plan.hosted.clear();
    for (int portal : portals) {
        const int host = destinations[portal].host;
        if (host < 0) continue;
        auto found = std::find_if(plan.hosted.begin(), plan.hosted.end(),
                                  [host](const auto& entry) { return entry.first == host; });
        if (found == plan.hosted.end()) {
            plan.hosted.emplace_back(host, std::vector<int32_t>{});
            found = plan.hosted.end() - 1;
        }
        found->second.push_back(portal);
    }
    for (auto& [host, hosted] : plan.hosted) {
        for (size_t i = 1; i < hosted.size(); ++i) {
            const int32_t key = hosted[i];
            size_t j = i;
            while (j > 0 && byZIndex(key, hosted[j - 1]) < 0) {
                hosted[j] = hosted[j - 1];
                --j;
            }
            hosted[j] = key;
        }
    }
    struct Window {
        int root;
        WindowPresentation presentation;
        std::vector<int32_t> portals;
    };
    std::vector<Window> windows;
    for (int node : plan.portals) {
        if (!policyTrue(prop(node, "nativeWindow"))) continue;
        const WindowPresentation presentation = windowPresentation(node);
        if (presentation.target < 0) continue;
        Window window{node, presentation, {node}};
        for (int portal : portals) {
            const Destination& destination = destinations[portal];
            if (destination.host < 0 && destination.window == node && portal != node)
                window.portals.push_back(portal);
        }
        windows.push_back(std::move(window));
    }
    for (size_t i = 1; i < windows.size(); ++i) {
        Window key = std::move(windows[i]);
        size_t j = i;
        while (j > 0 && key.presentation.order < windows[j - 1].presentation.order) {
            windows[j] = std::move(windows[j - 1]);
            --j;
        }
        windows[j] = std::move(key);
    }
    auto& app = plan.frame.app;
    for (size_t at = 0; at < app.size(); at += 2) portalLevels.erase(app[at]);
    app.clear();
    for (int portal : portals)
        if (destinations[portal].host < 0 && destinations[portal].window < 0)
            app.insert(app.end(), {portal, 0});
    // a level starts at each presentation over the app; with none, every app
    // portal paints after the frame's one base step
    std::vector<int> starts;
    for (size_t at = 0; at < app.size(); at += 2)
        if (presentsOverApp(app[at])) starts.push_back(at);
    const bool overApp = !starts.empty();
    plan.frame.overApp = overApp;
    if (starts.size() > kMaxBases) starts.erase(starts.begin(), starts.end() - kMaxBases);
    if (starts.empty()) starts.push_back(0);
    for (size_t at = 0; at < app.size(); at += 2) {
        const int level = std::count_if(starts.begin(), starts.end(),
                                        [at](int start) { return size_t(start) <= at; });
        app[at + 1] = level;
        portalLevels[app[at]] = {tagOf(app[at]), level};
    }
    plan.frame.top = starts.size();
    plan.revision = ++planRevision;
    // revision and counts, then rows: each portal as slot, host, window;
    // each app portal as slot and level; each window as root, target, order
    // and its portals; each host as slot and its portals
    std::vector<double>& out = plan.buffer;
    out.resize(kPlanHeaderSize + 1);
    auto* header = out.data() + 1;
    header[kPlanRevision] = plan.revision;
    header[kPlanPortalCount] = portals.size();
    header[kPlanAppCount] = app.size() / 2;
    header[kPlanTop] = plan.frame.top;
    header[kPlanWindowCount] = windows.size();
    header[kPlanHostCount] = plan.hosted.size();
    for (int portal : portals)
        out.insert(out.end(), {double(portal), double(destinations[portal].host),
                               double(destinations[portal].window)});
    out.insert(out.end(), app.begin(), app.end());
    auto& guest = plan.guestPlan;
    guest.assign({0, double(app.size() / 2), double(windows.size())});
    for (size_t at = 0; at < app.size(); at += 2) guest.push_back(app[at]);
    plan.frame.windows.clear();
    for (Window& window : windows) {
        out.insert(out.end(), {double(window.root), double(window.presentation.target),
                               window.presentation.order, double(window.portals.size())});
        out.insert(out.end(), window.portals.begin(), window.portals.end());
        guest.insert(guest.end(), {double(window.root), double(window.presentation.target),
                                   window.presentation.order, double(window.portals.size())});
        guest.insert(guest.end(), window.portals.begin(), window.portals.end());
        plan.frame.windows.push_back({window.presentation.target, std::move(window.portals)});
    }
    guest[0] = guest.size();
    for (const auto& [host, hosted] : plan.hosted) {
        out.insert(out.end(), {double(host), double(hosted.size())});
        out.insert(out.end(), hosted.begin(), hosted.end());
    }
    out.front() = out.size();
}

RootPlan& planned(int root, double treeVersion, double layoutVersion, double resultVersion) {
    RootPlan& plan = indexed(root, treeVersion);
    if (plan.planned && plan.planLayoutVersion == layoutVersion) return plan;
    std::vector<double> inputs = planInputs(plan);
    plan.planLayoutVersion = layoutVersion;
    if (plan.planned && inputs == plan.inputs) return plan;
    if (inputs != plan.inputs) noteChanged(root);
    plan.inputs = std::move(inputs);
    plan.planned = true;
    build(plan, layoutVersion, resultVersion);
    return plan;
}

// the plan's hosted portals and app portals for the walk, which draws each
// hosted portal after its host's children and each app portal after the
// root's walk. returns the hosts whose list changed, whose enclosing
// recordings draw the hosted content
// each hosted, displayed portal with its host, in plan order except that a
// portal hosted inside another portal follows that portal, so positions
// publish outside in
void syncHostPositions(RootPlan& plan) {
    std::unordered_set<int> placed;
    const std::function<void(int)> place = [&](int portal) {
        if (placed.count(portal)) return;
        const int host = plan.destinations[portal].host;
        if (host < 0 || policyText(policyStyle(portal, "display"), "none")) return;
        int enclosing = parentOf(host);
        while (enclosing >= 0 && !isPortalView(enclosing)) enclosing = parentOf(enclosing);
        placed.insert(portal);
        if (enclosing >= 0) place(enclosing);
        auto& table = peach_core_scene::sceneSlots();
#ifndef PEACH_CORE_ABI
        peach_portal_refresh_host(table.handle(host));
#endif
        const auto* position = peach_scene_absolute_position(host, 1, 0);
        const auto* layout = table.doubles(portal);
        if (layout[peach_scene::kX] == position[0] && layout[peach_scene::kY] == position[1]) return;
        const auto handle = table.handle(portal);
#ifdef PEACH_CORE_ABI
        if (peach_scene_geometry_write(portal, 0, position[0], position[1],
                layout[peach_scene::kWidth], layout[peach_scene::kHeight], 0))
            peach_scene_dirty(portal, 1, 0);
        table.frameChanged(handle);
#else
        peach_portal_preserve_layout(handle);
        const int changed = peach_node_layout_commit(handle, position[0], position[1],
            layout[peach_scene::kWidth], layout[peach_scene::kHeight], 0);
        peach_portal_layout_committed(changed);
#endif
    };
    const auto* record = plan.buffer.data() + 1;
    for (int i = 0; i < record[kPlanPortalCount]; i++)
        place(int(record[kPlanHeaderSize + i * 3]));
}

void publish(RootPlan& plan, int root) {
    output.assign(1, 0);
    if (plan.publishedRevision == plan.revision) return;
    plan.publishedRevision = plan.revision;
    std::vector<int> changed;
    const auto publishHosted = [](int host, const std::vector<int32_t>& portals) {
#ifdef PEACH_CORE_ABI
        auto* output = peach_portal_hosted(host, portals.size());
        if (!portals.empty()) std::copy(portals.begin(), portals.end(), output);
#else
        peach_scene_ownership::setPortals(host, portals);
#endif
    };
    std::map<int, Published> next;
    for (const auto& [host, portals] : plan.hosted) next[host] = {tagOf(host), portals};
    for (const auto& [host, was] : plan.published) {
        if (next.count(host) || tagOf(host) != was.tag) continue;
        publishHosted(host, {});
        changed.push_back(host);
    }
    for (const auto& [host, entry] : next) {
        publishHosted(host, entry.portals);
        const auto was = plan.published.find(host);
        if (was == plan.published.end() || was->second.tag != entry.tag ||
            was->second.portals != entry.portals)
            changed.push_back(host);
    }
    plan.published = std::move(next);
    const auto& app = plan.frame.app;
    int32_t* rows = peach_portal_over_app(root, app.size() / 2, plan.frame.top);
    for (size_t at = 0; at < app.size() / 2; at++) {
        rows[at * 3] = app[at * 2];
        rows[at * 3 + 1] = tagOf(app[at * 2]);
        rows[at * 3 + 2] = app[at * 2 + 1];
    }
    peach_portal_over_app_finish(root);
    if (!changed.empty() && hasClientBoundaries()) {
        const uint32_t cause = peach_paint_intern("hosted-portals", sizeof("hosted-portals") - 1);
        for (int host : changed) {
            const int edited = editBoundary(host, 0, BoundaryEdit::client);
            if (edited >= 0) peach_host_note_invalidation(edited, host, cause);
        }
    }
}

// where a change at `slot` repaints, split by paint phase: unhosted portal
// content paints after the whole source tree (the portal bucket), and a glass
// surface's content paints after its own backdrop capture (damage.h
// addGlassContent). `keepsOwnCapture`: the change leaves everything the node
// paints before its own glass backdrop capture as it was. writes bucket,
// glass tag and level
void damagePhase(int slot, bool keepsOwnCapture, double treeVersion, double layoutVersion,
                 double resultVersion) {
    const auto glassStyle = [](int at) { return (policyInteger(at, kFlags) & peach_scene::kLiquidGlassStyle) != 0; };
    int glass = keepsOwnCapture && glassStyle(slot) ? slot : -1;
    int level = 0, hidden = 0;
    for (int current = slot; current >= 0;) {
        // a menu source hidden since its last paint paints nothing where it
        // sits: the menu's portal draws what it shows
        if (policyStyle(current, "_portalSourceHidden").truthy() &&
            policyInteger(current, peach_scene::kPaintKind) == peach_scene::kKindSkip)
            hidden = 1;
        if (isPortalView(current)) {
            const int root = rootOf(current);
            RootPlan& plan = indexed(root, treeVersion);
            const int host = findHost(plan, current, layoutVersion, resultVersion);
            if (host >= 0) {
                current = host;
                continue;
            }
            // a portal under every retained base repaints with the root
            const auto found = portalLevels.find(current);
            level = found != portalLevels.end() && found->second.first == tagOf(current)
                        ? found->second.second : 0;
            break;
        }
        if (!hidden && glass < 0 && current != slot && glassStyle(current)) glass = current;
        current = parentOf(current);
    }
    // what shows a hidden source presents over the source's level
    level += hidden;
    output.assign({double(glass >= 0 ? 3 : level > 0 ? 1 : 0), double(glass >= 0 ? tagOf(glass) : 0),
                   double(level)});
}

}  // namespace

bool overAppPortal(int slot) { return isPortalView(slot) && presentsOverApp(slot); }

// boundary edits need the current destination, before the frame publishes it
int plannedHost(int slot) {
    auto& table = peach_core_scene::sceneSlots();
    int root = slot;
    for (;;) {
        const auto* record = table.record(table.handle(root));
        if (!record) break;
        const int parent = table.resolve(record->parent);
        if (parent < 0) break;
        root = parent;
    }
    const auto& plan = planned(rootOf(root), table.clocks[0], table.clocks[3], table.clocks[5]);
    const auto destination = plan.destinations.find(slot);
    return destination == plan.destinations.end() ? -1 : destination->second.host;
}

const FramePlan& framePlan(int slot) {
    static const FramePlan empty;
    const auto found = plans.find(rootOf(slot));
    return found == plans.end() ? empty : found->second.frame;
}

const FramePlan& prepareFramePlan(int slot, double tree, double layout, double result) {
    return planned(rootOf(slot), tree, layout, result).frame;
}

const std::vector<int32_t>* currentHostedPortals(int slot) {
    const auto& clocks = peach_core_scene::sceneSlots().clocks;
    const auto& plan = planned(rootOf(slot), clocks[0], clocks[3], clocks[5]);
    for (const auto& [host, portals] : plan.hosted)
        if (host == slot) return &portals;
    return nullptr;
}

bool hasHostedPaint(int slot) {
    const auto* portals = currentHostedPortals(slot);
    return portals && !portals->empty();
}

std::vector<int> subtreePortals(int slot) {
    const auto& clocks = peach_core_scene::sceneSlots().clocks;
    const auto& plan = indexed(rootOf(slot), clocks[0]);
    std::vector<int> result;
    for (int portal : plan.portals) {
        int at = portal;
        while (at >= 0 && at != slot) at = parentOf(at);
        if (at == slot) result.push_back(portal);
    }
    return result;
}

std::vector<int> takeChangedRoots() { return std::exchange(changedRoots, {}); }

bool frameNeedsClient(int slot) {
    const auto found = plans.find(rootOf(slot));
    if (found == plans.end()) return false;
    return !found->second.frame.windows.empty();
}

const RootPlan* paintPlan(int root) {
    const auto found = plans.find(root);
    return found == plans.end() ? nullptr : &found->second;
}

int paintParent(const RootPlan* plan, int root, int slot) {
    if (slot == root) return -1;
    if (plan && isPortalView(slot)) {
        const auto destination = plan->destinations.find(slot);
        if (destination != plan->destinations.end())
            return destination->second.host >= 0 ? destination->second.host : root;
    }
    if (policyInteger(slot, kFlags) & peach_scene::kHoisted) {
        auto& table = peach_core_scene::sceneSlots();
        if (const auto* record = table.record(table.handle(slot))) {
            const int host = table.resolve(record->stacking.host);
            if (host >= 0) return host;
        }
    }
    return parentOf(slot);
}

template<class Visit>
void paintPortals(const RootPlan* plan, int root, int parent, const Visit& visit) {
    if (!plan) return;
    if (parent == root) {
        for (size_t at = 0; at < plan->frame.app.size(); at += 2) visit(plan->frame.app[at]);
        for (int target : {0, 1})
            for (const auto& window : plan->frame.windows)
                if (target == window.target)
                    for (int portal : window.portals) visit(portal);
    } else {
        const auto hosted = std::find_if(plan->hosted.begin(), plan->hosted.end(),
            [parent](const auto& entry) { return entry.first == parent; });
        if (hosted != plan->hosted.end())
            for (int portal : hosted->second) visit(portal);
    }
}

bool paintsAbove(int root, int first, int second) {
    const auto& clocks = peach_core_scene::sceneSlots().clocks;
    const auto* plan = &planned(root, clocks[0], clocks[3], clocks[5]);
    const auto path = [&](int slot) {
        std::vector<int> result;
        for (int at = slot; at >= 0; at = paintParent(plan, root, at)) result.push_back(at);
        return result;
    };
    const auto left = path(first), right = path(second);
    const auto branches = std::mismatch(left.rbegin(), left.rend(), right.rbegin(), right.rend());
    if (branches.second == right.rend()) return true;
    if (branches.first == left.rend() || branches.first == left.rbegin()) return false;

    const int common = *(branches.first - 1);
    const auto& children = peach_paint::paintOrder(common);
    const auto rank = [&](int slot) {
        if (!(policyInteger(slot, kFlags) & peach_scene::kPortalView)) {
            const auto place = std::find(children.begin(), children.end(), slot);
            return place == children.end() ? -1 : int(place - children.begin());
        }
        int position = children.size(), found = -1;
        paintPortals(plan, root, common, [&](int portal) {
            if (portal == slot) found = position;
            ++position;
        });
        return found;
    };
    const int firstRank = rank(*branches.first), secondRank = rank(*branches.second);
    return firstRank >= 0 && secondRank >= 0 && firstRank > secondRank;
}

extern "C" double peach_node_clock(int column, double delta);

double portalPlanHotOp(int slot, int operation) {
    const double tree = peach_node_clock(0, 0), layout = peach_node_clock(3, 0),
                 result = peach_node_clock(5, 0);
    const auto root = rootOf(slot);
    if (operation == kQueryHost) {
        return findHost(indexed(root, tree), slot, layout, result);
    }
    auto& plan = planned(root, tree, layout, result);
    if (operation == kQueryPublish) {
        publish(plan, root);
        return 0;
    }
    if (operation == kQueryHostOrder) {
        syncHostPositions(plan);
        return 0;
    }
    return operation == kQueryPlan ? reinterpret_cast<uintptr_t>(plan.buffer.data()) : 0;
}

const bool portalPlanHot = peach::shell::hot::add(peach::shell::hot::kPortalPlan,
    [](double slot, double operation, double, double) -> double {
        return portalPlanHotOp(static_cast<int>(slot), static_cast<int>(operation));
    });

const bool paintOrderHot = peach::shell::hot::add(peach::shell::hot::kPaintsAbove,
    [](double first, double second, double operation, double) -> double {
        const int slot = static_cast<int>(first);
        if (slot < 0) return operation == 1 ? -1 : 0;
        const int root = rootOf(slot);
        if (operation == 1 || operation == 2) {
            const RootPlan& plan = planned(root, peach_node_clock(0, 0), peach_node_clock(3, 0),
                                           peach_node_clock(5, 0));
            if (operation == 1) return paintParent(&plan, root, slot);
            static std::vector<double> output;
            output.assign(1, 0);
            for (const int child : peach_paint::paintOrder(slot))
                if (!isPortalView(child)) output.push_back(child);
            paintPortals(&plan, root, slot, [&](int portal) {
                if (portal != slot) output.push_back(portal);
            });
            output[0] = output.size();
            return reinterpret_cast<uintptr_t>(output.data());
        }
        return paintsAbove(root, slot, static_cast<int>(second));
    });

}  // namespace peach_portals

// the first client boundary above each slot and the path child under it, shared by the
// invalidations one scene import makes after its commit has linked parents and stacking
struct BoundaryClimb { uint32_t epoch = 0; int boundary = -1, child = -1; };
static std::vector<BoundaryClimb> importBoundaryClimbs;
static std::vector<int> importBoundaryPath;
static uint32_t importBoundaryEpoch = 0;
static uint32_t importBoundarySerial = 0;

static int editBoundary(int slot, int mutation, peach_portals::BoundaryEdit mode) {
    using namespace peach_portals;
    auto& table = peach_core_scene::sceneSlots();
    const size_t cap = table.capacity();
    const int32_t* ints = peach_scene::scene_integers;
    const auto above = [&](int at) -> int {
        if (at < 0 || static_cast<size_t>(at) >= cap) return -1;
        const auto& s = table.slot(at);
        if (s.state == peach_core_scene::State::free || !s.record) return -1;
        const auto* record = s.record.get();
        int next = record->stacking.host ? table.resolve(record->stacking.host) : -1;
        if (next < 0 && mode == BoundaryEdit::client && isPortalView(at)) next = plannedHost(at);
        return next < 0 ? (record->parent ? table.resolve(record->parent) : -1) : next;
    };
    int child = -1;
    if (ints && mode == BoundaryEdit::imported && importBoundaryEpoch && slot >= 0) {
        if (importBoundaryClimbs.size() < cap) importBoundaryClimbs.resize(cap);
        auto& path = importBoundaryPath;
        path.clear();
        while (slot >= 0 && !(ints[slot * peach_scene::kI32Stride + kFlags] & peach_scene::kJsBoundary)) {
            const auto& known = importBoundaryClimbs[slot];
            if (known.epoch == importBoundaryEpoch) {
                child = known.child;
                slot = known.boundary;
                break;
            }
            path.push_back(slot);
            child = slot;
            slot = above(slot);
        }
        for (const int at : path) importBoundaryClimbs[at] = {importBoundaryEpoch, slot, child};
        if (slot < 0) return -1;
    }
    while (slot >= 0) {
        if (ints && !(ints[slot * peach_scene::kI32Stride + kFlags] & peach_scene::kJsBoundary)) {
            child = slot;
            slot = above(slot);
            continue;
        }
        const int boundary = peach_host_edit_boundary_at(slot, child, mutation, mode);
        if (boundary < -1) {
            child = slot;
            slot = above(slot);
            continue;
        }
        if (mode != BoundaryEdit::probe)
            for (int path = slot, at = above(slot); at >= 0; path = at, at = above(at)) {
                if (ints && !(ints[at * peach_scene::kI32Stride + kFlags] & peach_scene::kJsBoundary))
                    continue;
                if (peach_host_edit_baked_at(at, path) == -1) break;
            }
        return boundary;
    }
    return -1;
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_host_edit_boundary(peach_node node, int mutation,
                                                           int invalidate, int cause) {
    if (!hasClientBoundaries()) return -1;
    using peach_portals::BoundaryEdit;
    const int slot = peach_core_scene::sceneSlots().resolve(node);
    const int edited = editBoundary(slot, mutation,
        invalidate ? BoundaryEdit::client : BoundaryEdit::probe);
    if (edited >= 0 && invalidate) peach_host_note_invalidation(edited, slot, cause);
    return edited;
}

extern "C" void peach_host_invalidate(int slot, int geometry) {
    if (slot >= 0) {
        const auto* ints = peach_scene::scene_integers;
        if (geometry || (ints && ints[slot * peach_scene::kI32Stride + peach_scene::kParent] >= 0))
            peach_host_note_moved(slot);
    }
    if (hasClientBoundaries())
        editBoundary(slot, geometry ? 1 : 0, peach_portals::BoundaryEdit::imported);
}

extern "C" void peach_host_invalidate_batch(int begin) {
    if (!begin) {
        importBoundaryEpoch = 0;
        return;
    }
    if (++importBoundarySerial == 0) {
        importBoundarySerial = 1;
        std::fill(importBoundaryClimbs.begin(), importBoundaryClimbs.end(), BoundaryClimb{});
    }
    importBoundaryEpoch = importBoundarySerial;
}

// the portal plan's one query. `query` 0 returns `slot`'s root's plan buffer;
// 1 the host the portal view `slot` reparents into, or -1; 2 installs the
// root's hosted and app portal lists for the walk and returns the hosts whose
// list changed; 3 and 4 the damage phase of a change at `slot`, 4 when it
// keeps the node's own glass capture; 5 the root's hosted portals and their
// hosts in position publish order
extern "C" const double* peach_portal_plan(int query, int slot,
                                                               double treeVersion,
                                                               double layoutVersion,
                                                               double resultVersion) {
    using namespace peach_portals;
    if (query == kQueryDamage || query == kQueryDamageOwnCapture) {
        // a released node paints nowhere a phase could split
        if (slot < 0) {
            output.assign(3, 0);
            return output.data();
        }
        damagePhase(slot, query == kQueryDamageOwnCapture, treeVersion, layoutVersion,
                    resultVersion);
        return output.data();
    }
    const int root = rootOf(slot);
    if (query == kQueryHost) {
        RootPlan& plan = indexed(root, treeVersion);
        output.assign(1, findHost(plan, slot, layoutVersion, resultVersion));
        return output.data();
    }
    RootPlan& plan = planned(root, treeVersion, layoutVersion, resultVersion);
    if (query == kQueryPublish) {
        publish(plan, root);
        return output.data();
    }
    if (query == kQueryHostOrder) {
        syncHostPositions(plan);
        output.assign(1, 0);
        return output.data();
    }
    return query == kQueryGuestPlan ? plan.guestPlan.data() : plan.buffer.data() + 1;
}

extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_portal_plan_current(int query, int slot) {
    const auto& clocks = peach_core_scene::sceneSlots().clocks;
    return peach_portal_plan(query, slot, clocks[0], clocks[3], clocks[5]);
}
