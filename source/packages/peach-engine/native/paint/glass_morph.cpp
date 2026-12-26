#include "glass_morph.h"
#include "../core/js_math.h"

#include <algorithm>
#include <cmath>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <emscripten/emscripten.h>

namespace peach_glass_morph_frame {
namespace {
enum Kind { Persistent, Added, Removed, Faded, Materialized, Dematerialized };
struct Pose { double x, y, width, height, radius; };
struct Role {
    int kind;
    Pose from, to;
    double delay, duration, drift;
    int cross;
};
struct Morph {
    double elapsed, now, start, scale, damping;
    bool swells, resizes;
    int collapses;
    bool vertical;
    std::vector<Role> roles;
};
struct Frame { Pose glass, content; };

double step(double t, double response, double damping) {
    if (t <= 0) return 0;
    if (!(response > 0 && std::isfinite(response))) return 1;
    const double w = 2 * M_PI / response;
    if (damping >= 1) return 1 - (1 + w * t) * std::exp(-w * t);
    const double wd = w * std::sqrt(1 - damping * damping);
    return 1 - std::exp(-damping * w * t) *
        (std::cos(wd * t) + damping * w / wd * std::sin(wd * t));
}
double impulse(double t, double response, double damping) {
    if (t <= 0 || !(response > 0 && std::isfinite(response))) return 0;
    const double w = 2 * M_PI / response;
    if (damping >= 1) return w * t * std::exp(-w * t);
    return std::exp(-damping * w * t) * std::sin(w * std::sqrt(1 - damping * damping) * t);
}
double landed(double u) {
    if (u >= 1) return 1;
    const double raw = step(u, 2 * M_PI / 6.15, 0.65);
    return u < 0.9 ? raw : raw + (1 - raw) * ((u - 0.9) / (1 - 0.9));
}
double distance(const Pose& a, const Pose& b) {
    return peach_js::hypot(a.x + a.width / 2 - (b.x + b.width / 2),
                           a.y + a.height / 2 - (b.y + b.height / 2));
}
Pose lerp(const Pose& a, const Pose& b, double t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
            a.width + (b.width - a.width) * t, a.height + (b.height - a.height) * t,
            a.radius + (b.radius - a.radius) * t};
}
Pose scaled(const Pose& p, double sx, double sy) {
    const double w = peach_js::max(0, p.width * sx), h = peach_js::max(0, p.height * sy);
    return {p.x + p.width / 2 - w / 2, p.y + p.height / 2 - h / 2, w, h,
            peach_js::max(0, p.radius * (p.width < p.height ? sx : sy))};
}
Pose scaled(const Pose& p, double s) { return scaled(p, s, s); }
struct Box { double left, top, right, bottom, near; };
Box collapseBox(const Role& role, const Morph& m) {
    const double seconds = m.elapsed / 1000;
    const double near = step(seconds / m.scale, 0.5, m.damping);
    const double far = 0.899 * step(seconds - 0.017, 0.108, 0.689) +
                       (1 - 0.899) * step(seconds - 0.017, 0.413, 1);
    const auto axis = [&](double f0, double f1, double t0, double t1) {
        return std::fabs(t0 - f0) > std::fabs(t1 - f1)
            ? std::pair<double, double>{f0 + (t0 - f0) * far, f1 + (t1 - f1) * near}
            : std::pair<double, double>{f0 + (t0 - f0) * near, f1 + (t1 - f1) * far};
    };
    const auto x = axis(role.from.x, role.from.x + role.from.width,
                        role.to.x, role.to.x + role.to.width);
    const auto y = axis(role.from.y, role.from.y + role.from.height,
                        role.to.y, role.to.y + role.to.height);
    return {x.first, y.first, x.second, y.second, near};
}
Frame roleAt(int index, const Morph& m) {
    const auto& r = m.roles[index];
    const double u = r.duration <= 0 ? 1 : std::clamp((m.elapsed - r.delay) / r.duration, 0.0, 1.0);
    const bool slides = distance(r.from, r.to) > 0.5;
    const double own = (m.elapsed - r.delay) / 1000 / m.scale;
    const auto outsetAt = [&](double seconds) {
        if (!m.swells) return 0.0;
        const double side = std::min({86.0, r.to.width, r.to.height});
        if (m.resizes) return 7.19 * side * std::max(0.0, seconds) * impulse(seconds, 0.41, 0.76);
        const double at = seconds / m.scale - 0.015;
        return 0.652 * side * (step(at, 0.38, 0.6) - step(at, 0.6, 0.6));
    };
    const auto glassOnly = [](Pose p) { return Frame{p, p}; };
    const double outset = outsetAt(m.elapsed / 1000);
    const double swell = 1 + outset / r.to.width, verticalSwell = 1 + outset / r.to.height;
    const double drift = r.drift * 0.58 * outsetAt(m.elapsed / 1000 - 0.01 * m.scale);
    const double lift = r.cross == 0 ? 0 : outset / 2;
    const auto drifted = [&](Pose p) {
        p.x += m.vertical ? lift : drift;
        p.y += m.vertical ? drift : lift;
        return p;
    };
    if (r.kind == Persistent && m.collapses == index) {
        const auto box = collapseBox(r, m);
        const double seconds = m.elapsed / 1000 - 0.0067;
        const double grown = 9.566 * std::min({86.0, r.to.width, r.to.height}) *
            std::max(0.0, seconds) * impulse(seconds, 0.323, 0.764);
        const Pose frame{box.left, box.top, box.right - box.left, box.bottom - box.top,
                         r.from.radius + (r.to.radius - r.from.radius) * box.near};
        const Pose glass = scaled(frame, 1 + grown / frame.width, 1 + grown / frame.height);
        const double size = 0.2 + 0.8 * step(m.elapsed / 1000 - (-0.0038), 0.307, 0.739);
        const double anchor = r.from.x + 0.4 * r.from.height;
        return {glass, {anchor + (r.to.x - anchor) * step(m.elapsed / 1000 - (-0.0112), 0.402, 0.828),
                        glass.y + glass.height / 2 - r.to.height * size / 2,
                        r.to.width * size, r.to.height * size, r.to.radius}};
    }
    if (r.kind == Persistent) {
        const bool covered = std::any_of(m.roles.begin(), m.roles.end(), [&](const Role& other) {
            return other.kind == Added && distance(other.to, r.from) < 0.5;
        });
        const double eased = covered ? step(own, 0.62, 1) : step(own, 0.5, m.damping);
        const Pose frame = lerp(r.from, r.to, eased);
        Pose content = frame;
        content.width = r.to.width;
        content.height = r.to.height;
        return {drifted(scaled(frame, 1 + outset / frame.width, 1 + outset / frame.height)),
                drifted(scaled(content, swell, verticalSwell))};
    }
    const bool persistent = std::any_of(m.roles.begin(), m.roles.end(), [](const Role& other) {
        return other.kind == Persistent;
    });
    if (r.kind == Added) {
        const double arriving = m.resizes ? step(own, 0.5, 0.85) : step(own, 0.465, 0.75);
        const double grow = persistent ? (0.2 + 0.8 * arriving) * swell
                                      : step(own + 0.025, 0.5, 0.75) * swell;
        return glassOnly(drifted(scaled(slides ? lerp(r.from, r.to, persistent ? arriving : landed(u)) : r.to,
                                        grow, grow / swell * verticalSwell)));
    }
    if (r.kind == Materialized) return glassOnly(scaled(r.to, 1 + 0.2 * (1 - step(own, 0.5, 1))));
    if (r.kind == Faded || r.kind == Dematerialized)
        return glassOnly(scaled(r.from, 1 + 0.2 * step(own, 0.5, 1)));
    if (m.collapses >= 0) {
        const auto& kept = m.roles[m.collapses];
        const auto box = collapseBox(kept, m);
        const double cx = r.from.x + r.from.width / 2, cy = r.from.y + r.from.height / 2;
        const double kx = kept.from.x + kept.from.width / 2, ky = kept.from.y + kept.from.height / 2;
        const double ride = m.vertical
            ? (cy > ky ? box.bottom - (kept.from.y + kept.from.height) : box.top - kept.from.y)
            : (cx > kx ? box.right - (kept.from.x + kept.from.width) : box.left - kept.from.x);
        Pose riding = r.from;
        if (m.vertical) riding.y += 0.833 * ride;
        else riding.x += 0.833 * ride;
        const double seconds = own;
        return glassOnly(scaled(lerp(riding, r.to, step(seconds - 0.0696, 0.3675, 1)),
                                 1 - 0.8237 * step(seconds - 0.0616, 0.4772, 0.7821)));
    }
    if (persistent) return glassOnly(scaled(lerp(r.from, r.to, step(own, 0.46, 0.544)),
                                            1 - 0.8 * step(own, 0.5, 0.7)));
    return glassOnly(scaled(slides ? lerp(r.from, r.to, step(own, 0.46, 0.75)) : r.from,
                             1 - step(own, 0.485, 1)));
}
void writePose(double* out, const Pose& p) {
    out[0] = p.x; out[1] = p.y; out[2] = p.width; out[3] = p.height; out[4] = p.radius;
}
Pose readPose(const double* p) { return {p[0], p[1], p[2], p[3], p[4]}; }
}

// one frame header followed by roles; output rows hold glass, content and material state.
void sample(const double* input, int count, double* output) {
    Morph m{input[0], input[1], input[2], input[3], input[4], input[5] != 0,
            input[6] != 0, static_cast<int>(input[7]), input[8] != 0, {}};
    for (int i = 0; i < count; i++) {
        const double* p = input + kHeader + i * kRole;
        m.roles.push_back({static_cast<int>(p[0]), readPose(p + 1), readPose(p + 6),
                           p[11], p[12], p[13], static_cast<int>(p[14])});
    }
    const double materialT = std::clamp(m.elapsed / (242 * m.scale), 0.0, 1.0);
    for (int i = 0; i < count; i++) {
        const auto& r = m.roles[i];
        const auto frame = roleAt(i, m);
        double* out = output + i * kFrame;
        writePose(out, frame.glass);
        writePose(out + 5, frame.content);
        out[10] = materialT * materialT * (3 - 2 * materialT);
        const double own = std::max(0.0, (m.elapsed - r.delay) / 1000 / m.scale);
        const double replaced = m.collapses == i ? step(m.elapsed / 1000 - 0.0073, 0.25, 1)
            : step(std::max(0.0, m.elapsed - r.delay) / 1000, 0.41, 0.76);
        const double departing = m.collapses >= 0 ? step(own - 0.0595, 0.5, 0.7)
                                                  : step(own, 0.5, 0.7);
        const double empty = step(own, 0.5, 1);
        const double fade = r.kind == Dematerialized ? 1 - empty
                            : r.kind == Faded ? 1 - step(own, 0.25, 1) : 1;
        const double materialize = r.kind == Materialized ? 0.08 * step(own, 0.1, 1) +
            0.92 * step(std::max(0.0, own - 0.085), 0.52, 1) : 1;
        out[11] = r.kind == Faded || r.kind == Dematerialized ? fade
                   : r.kind == Materialized ? materialize : NAN;
        out[12] = r.kind == Persistent ? (m.swells ? 10 * std::max(0.0, step(own, 0.465, 0.75) - step(own - 0.2, 0.465, 0.75)) : 0)
            : r.kind == Added ? 10 * std::max(0.0, 1 - replaced)
            : r.kind == Materialized ? 10 * (1 - empty) : 10 * (r.kind == Removed ? departing : empty);
        out[13] = r.kind == Added ? std::clamp(replaced, 0.0, 1.0)
                    : r.kind == Removed ? std::max(0.0, 1 - departing)
                    : r.kind == Materialized ? empty : fade;
        out[14] = r.kind == Persistent ? m.start : NAN;
        out[15] = replaced;
        out[16] = m.collapses == i ? r.from.x +
            (r.to.x + r.to.width - 0.72 * r.to.height - r.from.x) * step(m.elapsed / 1000 - 0.0114, 0.261, 1) : NAN;
        out[17] = m.collapses == i ? std::max(0.0, 1 - step((m.now - m.start) / 1000 - (-0.0702), 0.33, 0.814)) : NAN;
    }
}
namespace {
struct Member { double key, signature; Pose layout, from; bool materialize; };
bool equal(const Pose& a, const Pose& b) {
    return std::fabs(a.x - b.x) < 0.5 && std::fabs(a.y - b.y) < 0.5 &&
           std::fabs(a.width - b.width) < 0.5 && std::fabs(a.height - b.height) < 0.5 &&
           std::fabs(a.radius - b.radius) < 0.5;
}
Pose centered(const Pose& target, Pose member) {
    member.x = target.x + target.width / 2 - member.width / 2;
    member.y = target.y + target.height / 2 - member.height / 2;
    return member;
}
Pose portal(const Pose& target, Pose member) {
    const double radius = std::min({target.radius, target.width / 2, target.height / 2});
    const double cx = member.x + member.width / 2, cy = member.y + member.height / 2;
    member.x = std::max(target.x + radius, std::min(target.x + target.width - radius, cx)) - member.width / 2;
    member.y = std::max(target.y + radius, std::min(target.y + target.height - radius, cy)) - member.height / 2;
    return member;
}
double gap(const Pose& a, const Pose& b) {
    return peach_js::hypot(std::max({0.0, a.x - b.x - b.width, b.x - a.x - a.width}),
                           std::max({0.0, a.y - b.y - b.height, b.y - a.y - a.height}));
}
struct Selection { Role role; int before, after, material; };
}

void prepare(const double* input, const std::vector<Member>& before,
             const std::vector<Member>& after, std::vector<double>& output) {
    const int bn = before.size(), an = after.size();
    std::unordered_map<double, int> byKey;
    std::unordered_set<double> afterKeys;
    for (int i = 0; i < bn; i++) byKey[before[i].key] = i;
    for (const auto& member : after) afterKeys.insert(member.key);
    bool differs = bn != an;
    for (const auto& member : after) {
        const auto old = byKey.find(member.key);
        if (old == byKey.end() || !equal(before[old->second].layout, member.layout) ||
            before[old->second].signature != member.signature ||
            before[old->second].materialize != member.materialize) differs = true;
    }
    output.assign(10, 0);
    output[0] = differs;
    if (!differs || !input[4]) return;
    const double length = std::isnan(input[6]) ? (input[5] == 0 ? 0.55 : input[5] == 1 ? 0.35 : 0.5) : input[6];
    const double scale = length / kReferenceSpringResponse / (input[7] > 0 ? input[7] : 1);
    const double damping = input[5] == 0 ? (std::isnan(input[8]) ? 0.825 : input[8]) : 1;
    const double start = input[3] + (std::isnan(input[9]) ? 0 : input[9]) * 1000;
    double minX = INFINITY, maxX = -INFINITY, minY = INFINITY, maxY = -INFINITY;
    const auto bounds = [&](const Member& member) {
        const double x = member.layout.x + member.layout.width / 2;
        const double y = member.layout.y + member.layout.height / 2;
        minX = std::min(minX, x); maxX = std::max(maxX, x);
        minY = std::min(minY, y); maxY = std::max(maxY, y);
    };
    for (const auto& m : before) bounds(m);
    for (const auto& m : after) bounds(m);
    const bool vertical = maxX - minX < 0.5 && maxY - minY > 0.5;
    const auto axis = [&](const Pose& p) { return vertical ? p.y + p.height / 2 : p.x + p.width / 2; };
    std::vector<int> removed, resized;
    bool persistent = false;
    for (int i = 0; i < bn; i++) if (!afterKeys.count(before[i].key)) removed.push_back(i);
    bool adds = false;
    for (int i = 0; i < an; i++) {
        const auto found = byKey.find(after[i].key);
        if (found != byKey.end()) {
            persistent = true;
            const auto& from = before[found->second].from;
            if (std::fabs(from.width - after[i].layout.width) > 0.5 ||
                std::fabs(from.height - after[i].layout.height) > 0.5) resized.push_back(i);
        } else if (std::none_of(removed.begin(), removed.end(), [&](int gone) {
            return !after[i].materialize && !before[gone].materialize && distance(before[gone].from, after[i].layout) < 0.5;
        })) adds = true;
    }
    const auto nearest = [](const Pose& pose, const std::vector<Pose>& candidates) {
        Pose best = pose;
        double bestDistance = INFINITY;
        for (const auto& candidate : candidates) {
            const double d = distance(pose, candidate);
            if (d < bestDistance) { bestDistance = d; best = candidate; }
        }
        return best;
    };
    std::vector<Pose> beforePoses, afterPoses, resizedPoses;
    for (const auto& m : before) beforePoses.push_back(m.from);
    for (const auto& m : after) afterPoses.push_back(m.layout);
    for (int i : resized) resizedPoses.push_back(after[i].layout);
    std::vector<Selection> selections;
    for (int i = 0; i < an; i++) {
        const auto& member = after[i];
        const auto& to = member.layout;
        const auto found = byKey.find(member.key);
        int old = found == byKey.end() ? -1 : found->second;
        if (old < 0 && !member.materialize) {
            const auto taken = std::find_if(removed.begin(), removed.end(), [&](int gone) {
                return !before[gone].materialize && distance(before[gone].from, to) < 0.5;
            });
            if (taken != removed.end()) { old = *taken; removed.erase(taken); }
        }
        if (old >= 0) {
            const auto& from = before[old].from;
            const bool resizes = std::find(resized.begin(), resized.end(), i) != resized.end();
            selections.push_back({{Persistent, from, to, 0, kPersistentRoleMs * scale,
                resizes ? 0.0 : adds ? 1.0 : before[old].key == member.key && equal(from, to) ? -1.0 : 0.0,
                resizes && to.width >= from.width ? 1 : 0}, old, i,
                before[old].signature == member.signature ? -1 : old});
            continue;
        }
        if (member.materialize) {
            selections.push_back({{Materialized, to, to, 0, 1100 * scale, 0, 0}, -1, i, -1});
            continue;
        }
        const Pose source = nearest(to, bn > 0 ? beforePoses : afterPoses);
        const bool home = distance(source, to) < 0.5;
        const bool covered = std::any_of(afterPoses.begin(), afterPoses.end(), [&](const Pose& p) { return distance(p, source) < 0.5; });
        const double drift = resized.empty() ? 1 : peach_js::sign(axis(nearest(to, resizedPoses)) - axis(to));
        selections.push_back({{bn == 0 ? Materialized : Added,
            persistent ? portal(source, to) : centered(source, to), to,
            !home && persistent && covered ? 270 * scale : 0,
            bn == 0 ? 1100 * scale : home ? 0 : (400 + distance(source, to)) * scale,
            drift == 0 ? 1 : drift, resized.empty() ? 0 : 2}, -1, i, -1});
    }
    for (int old : removed) {
        const auto& from = before[old].from;
        if (before[old].materialize) {
            selections.push_back({{Dematerialized, from, from, 0, 1100 * scale, 0, 0}, old, -1, -1});
            continue;
        }
        bool inReach = false;
        for (int i = 0; i < bn; i++) if (i != old && gap(before[i].from, from) <= input[2]) inReach = true;
        for (const auto& member : after) if (gap(member.layout, from) <= input[2]) inReach = true;
        const Pose target = inReach && an > 0 ? nearest(from, afterPoses) : from;
        selections.push_back({{an == 0 ? Dematerialized : inReach ? Removed : Faded,
            from, persistent ? portal(target, from) : centered(target, from),
            inReach && !persistent ? 120 * scale : 0,
            (inReach || an == 0 ? 1100 : 350) * scale, 0, 0}, old, -1, -1});
    }
    const bool swells = std::any_of(selections.begin(), selections.end(), [](const Selection& s) { return s.role.kind == Added || s.role.kind == Removed; });
    double end = swells ? start + 1100 * scale : start;
    int collapses = -1;
    for (int i = 0; i < static_cast<int>(selections.size()); i++) {
        const auto& s = selections[i];
        end = std::max(end, start + s.role.delay + s.role.duration);
        if (s.material >= 0) end = std::max(end, start + 242 * scale);
        if (collapses < 0 && s.role.kind == Persistent &&
            std::find(resized.begin(), resized.end(), s.after) != resized.end() &&
            s.role.to.width * s.role.to.height < s.role.from.width * s.role.from.height) collapses = i;
    }
    output = {1, start, end, scale, damping, swells ? 1.0 : 0.0, resized.empty() ? 0.0 : 1.0,
              static_cast<double>(collapses), vertical ? 1.0 : 0.0, static_cast<double>(selections.size())};
    for (const auto& s : selections) {
        const size_t at = output.size();
        output.resize(at + 18);
        output[at] = s.role.kind;
        writePose(output.data() + at + 1, s.role.from);
        writePose(output.data() + at + 6, s.role.to);
        output[at + 11] = s.role.delay; output[at + 12] = s.role.duration;
        output[at + 13] = s.role.drift; output[at + 14] = s.role.cross;
        output[at + 15] = s.before; output[at + 16] = s.after; output[at + 17] = s.material;
    }
}

namespace {
struct ContainerState {
    double tag = 0, transaction = 0, end = 0;
    bool initialized = false, nullTransaction = true, active = false, finalPending = false;
    std::vector<Member> members;
    std::vector<double> sample, mappings, keys;
    std::unordered_map<double, Pose> rendered;
};
std::unordered_map<int, ContainerState> containers;
}

void retire(int slot) { if (!containers.empty()) containers.erase(slot); }
bool hasAny() { return !containers.empty(); }
bool hasContainer(int slot) { return !containers.empty() && containers.count(slot) != 0; }
bool hasAnyActive(double now) {
    for (const auto& [slot, state] : containers) {
        (void)slot;
        if (!state.active) continue;
        if (now < state.end || state.finalPending) return true;
    }
    return false;
}
void activeSlots(double now, std::vector<int>& out) {
    for (auto& [slot, state] : containers) {
        if (!state.active) continue;
        if (now < state.end) {
            out.push_back(slot);
        } else if (state.finalPending) {
            state.finalPending = false;
            out.push_back(slot);
        }
    }
}

void update(const double* input, std::vector<double>& output) {
    const int slot = input[0], count = input[5];
    auto& state = containers[slot];
    std::vector<Member> after;
    after.reserve(count);
    for (int i = 0; i < count; ++i) {
        const double* row = input + 16 + i * 8;
        auto box = readPose(row + 2);
        box.x += input[13];
        box.y += input[14];
        after.push_back({row[0], row[1], box, box, row[7] != 0});
    }
    if (!state.initialized || state.tag != input[1]) {
        state = ContainerState{};
        state.initialized = true;
        state.tag = input[1];
        state.nullTransaction = input[3];
        state.transaction = input[4];
        state.members = std::move(after);
        output = {1, 0, 0};
        return;
    }
    const double now = input[7];
    if (state.active && now >= state.end) {
        state.active = false;
        state.finalPending = false;
        state.rendered.clear();
    }
    const bool sameTransaction = (state.nullTransaction && input[3]) ||
        (!state.nullTransaction && !input[3] && state.transaction == input[4]);
    const bool animated = input[2] && !sameTransaction;
    state.nullTransaction = input[3];
    state.transaction = input[4];
    const double commit[] = {
        double(state.members.size()), double(count), input[6], animated ? input[15] : now, double(animated),
        input[8], input[9], input[10], input[11], input[12]};
    for (auto& member : state.members) {
        const auto previous = state.rendered.find(member.key);
        member.from = previous == state.rendered.end() ? member.layout : previous->second;
    }
    std::vector<double> prepared;
    prepare(commit, state.members, after, prepared);
    const bool changed = prepared[0] != 0;
    if (changed) {
        state.active = false;
        state.finalPending = false;
        if (animated) {
            const int roles = prepared[9];
            state.active = true;
            state.finalPending = true;
            state.end = prepared[2];
            state.sample.assign(9, 0);
            state.sample[2] = prepared[1];
            std::copy_n(prepared.data() + 3, 6, state.sample.data() + 3);
            state.keys.clear();
            state.mappings.clear();
            for (int i = 0; i < roles; ++i) {
                const double* role = prepared.data() + 10 + i * 18;
                state.sample.insert(state.sample.end(), role, role + 15);
                state.mappings.insert(state.mappings.end(), role + 15, role + 18);
                state.keys.push_back(role[16] >= 0 ? after[int(role[16])].key
                    : state.members[int(role[15])].key);
            }
        } else state.rendered.clear();
        state.members = std::move(after);
    }
    const int roles = state.active ? state.keys.size() : 0;
    output = {double(changed), double(state.active), double(roles)};
    if (!state.active) return;
    state.sample[0] = peach_js::max(0, now - state.sample[2]);
    state.sample[1] = now;
    std::vector<double> frames(roles * kFrame);
    sample(state.sample.data(), roles, frames.data());
    for (int i = 0; i < roles; ++i) {
        const double* frame = frames.data() + i * kFrame;
        state.rendered[state.keys[i]] = readPose(frame);
        output.insert(output.end(), state.mappings.data() + i * 3, state.mappings.data() + i * 3 + 3);
        const size_t at = output.size();
        output.insert(output.end(), frame, frame + kFrame);
        output[at] -= input[13];
        output[at + 1] -= input[14];
        output[at + 5] -= input[13];
        output[at + 6] -= input[14];
        if (!std::isnan(output[at + 16])) output[at + 16] -= input[13];
    }
}

}

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_glass_morph(int operation, int count) {
    static std::vector<double> input, output;
    if (count < 0) return nullptr;
    if (operation == 0) { input.resize(count); return input.data(); }
    if (operation != 1 || input.size() < 16 || input[5] < 0 ||
        input.size() != 16 + input[5] * 8) return nullptr;
    peach_glass_morph_frame::update(input.data(), output);
    return output.data();
}
