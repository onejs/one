#include "glass_author.h"

#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkSurface.h"

#include "glass_resolve.h"
#include "boundary_policy.h"
#include "glass_facts.h"
#include "paint_values.h"
#include "../core/js_math.h"
#include "../core/scene_slots.h"
#include "../fatal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../core/style/style_store.h"
#include "../core/style/border_style.h"

peach_paint::PaintValue paintGlassValues(int slot, int flags);
class SkCanvas;
class SkSurface;
extern "C" void peach_glass_program_frame(SkSurface* surface, double id, double dpr, double now);
extern "C" int peach_glass_program_draw(SkCanvas* canvas, int slot, double tag, double x,
                                        double y, double w, double h, int portal, int layered);
extern "C" void peach_glass_publish(int slot, double flattening, bool tenant);
extern "C" void peach_transform_translate(int slot, double width, double height);
extern "C" double* peach_glass_program_input();
extern "C" void peach_glass_program_begin(int slot, double id, double tag, double w, double h,
                                          double x, double y, int fixed, int rect);
extern "C" void peach_glass_program_op(int kind, double x, double y, double w, double h);
extern "C" void peach_glass_program_end();
extern "C" int peach_glass_config_resolve(double x, double y, double w, double h, int flags,
                                          double tintAmount, double surface, double tenantImage,
                                          double tenantScale, double motionSlot,
                                          double backdropKey);
extern "C" double peach_paint_glass_query(int operation, int slot, double a, double b, double c,
                                          double d);
extern "C" double* peach_glass_morph(int operation, int count);
extern "C" void peach_paint_glass_author(int slot, int morph, int emptyDraw);
extern "C" void peach_paint_glass_members_commit(int slot, double frame, double version,
                                                 int count);
extern "C" uint32_t peach_paint_intern(const char* bytes, int length);
extern "C" void peach_border_read(int slot, int dark);
double* glassContainerMembers(int container);
int glassContainerOwner(int slot, int* tag);
std::vector<double>& paintInputRecord();
extern double glassConfigRecord[peach_glass_resolve::kRecordLength];

extern "C" void peach_glass_cache_dispose(double surface);
extern "C" void peach_glass_blur_dispose(double parent);
extern int glassFrameLifecycle(int mode, SkSurface* surface, double id, double dpr, double value);

namespace peach_glass_author {
extern double frameTime;
namespace {

using peach_paint::PaintValue;
using peach_paint::kArray;
using peach_paint::kBoolean;
using peach_paint::kNull;
using peach_paint::kNumber;
using peach_paint::kObject;
using peach_paint::kString;
using peach_paint::kUndefined;
using Field = peach_glass_resolve::Field;
using peach_glass_resolve::fieldOffset;
using peach_glass_resolve::kRecordLength;

constexpr double kDefaultCapturePadding = 22;
constexpr int kInputLength = peach_glass_resolve::kInputLength;

bool present(const PaintValue& value) { return value.kind != kUndefined && value.kind != kNull; }
using peach_paint::kGlassHostLeaf;

double number(const PaintValue& value) {
    if (value.kind == kNumber) return value.number;
    if (value.kind == peach_paint::kBoundScalar) return value.numericValue();
    const auto& sample = value.get(kGlassHostLeaf);
    return sample.kind == kNumber ? sample.number : NAN;
}

bool samplesClient(const PaintValue& value) {
    if (value.members.count(kGlassHostLeaf)) return true;
    for (const auto& [field, child] : value.members)
        if (samplesClient(child)) return true;
    return std::any_of(value.elements.begin(), value.elements.end(), samplesClient);
}

bool animatedNumber(const PaintValue& value) {
    return value.kind == kObject || value.kind == kNull || value.kind == peach_paint::kBoundScalar;
}

void finiteNumber(PaintValue& value, double fallback = NAN) {
    const double sampled = number(value);
    value = {};
    if (std::isfinite(sampled) || std::isfinite(fallback)) {
        value.kind = kNumber;
        value.number = std::isfinite(sampled) ? sampled : fallback;
    }
}

PaintValue& field(PaintValue& value, const char* name) {
    return value.members[peach_paint::paintField(name)];
}

constexpr const char* kAnimatedGlassScalars[] = {
    "cornerRadius", "bodyOpacity", "materialization", "blurSigma", "vibrancy",
    "interactionIntensity", "thickness", "lightIntensity", "ambientStrength",
    "edgeAmbient", "chromaticAberration",
};
constexpr std::pair<const char*, int> kAnimatedGlassArrayFields[] = {
    {"tintColor", 3}, {"rimFold", 1}, {"rimFold", 2}, {"bodyLift", 1},
};

bool animatedMaterial(const PaintValue& glass) {
    for (const char* name : kAnimatedGlassScalars)
        if (animatedNumber(glass.get(name))) return true;
    for (const auto& [name, index] : kAnimatedGlassArrayFields) {
        const auto& values = glass.get(name).elements;
        if (index < static_cast<int>(values.size()) && animatedNumber(values[index])) return true;
    }
    for (const auto& contour : glass.get("contour").elements)
        if (animatedNumber(contour.get("opacity")) || animatedNumber(contour.get("opacityDark")))
            return true;
    for (const char* scheme : {"light", "dark"})
        for (const char* name : {"ambient", "key", "kick", "lobe"})
            if (animatedNumber(glass.get("rimLighting").get(scheme).get(name))) return true;
    for (const char* name : {"opacity", "opacityDark"})
        if (animatedNumber(glass.get("shadow").get(name))) return true;
    return animatedNumber(glass.get("interactionGlow").get("opacity")) ||
           animatedNumber(glass.get("adaptiveForeground").get("lightMaterial").get("baseLevel")) ||
           animatedNumber(glass.get("adaptiveForeground").get("darkMaterial").get("baseLevel"));
}

const PaintValue& presentedMaterial(const PaintValue& glass, PaintValue& sampled) {
    if (!animatedMaterial(glass)) return glass;
    sampled = glass;
    for (const char* name : kAnimatedGlassScalars) {
        const auto key = peach_paint::paintField(name);
        auto value = sampled.members.find(key);
        if (value == sampled.members.end()) continue;
        finiteNumber(value->second);
        if (!value->second.defined()) sampled.members.erase(value);
    }
    for (const auto& [name, index] : kAnimatedGlassArrayFields) {
        if (sampled.get(name).kind != kArray) continue;
        auto& values = field(sampled, name).elements;
        if (index >= static_cast<int>(values.size())) values.resize(index + 1);
        finiteNumber(values[index], 0);
    }
    if (sampled.get("contour").kind == kArray) for (auto& ring : field(sampled, "contour").elements) {
        auto& opacity = field(ring, "opacity");
        auto& dark = field(ring, "opacityDark");
        const bool animated = animatedNumber(opacity) || animatedNumber(dark);
        if (!present(dark)) dark = opacity;
        finiteNumber(opacity, 0);
        finiteNumber(dark, 0);
        auto& value = field(ring, "presented");
        value = {};
        value.kind = kBoolean;
        value.number = animated;
    }
    if (sampled.get("rimLighting").kind == kObject) for (const char* scheme : {"light", "dark"}) {
        auto& rim = field(field(sampled, "rimLighting"), scheme);
        for (const char* name : {"ambient", "key", "kick"}) finiteNumber(field(rim, name), 0);
        if (rim.get("lobe").defined()) finiteNumber(field(rim, "lobe"), 0);
    }
    if (sampled.get("shadow").kind == kObject) for (const char* name : {"opacity", "opacityDark"})
        finiteNumber(field(field(sampled, "shadow"), name), 0);
    if (sampled.get("interactionGlow").kind == kObject)
        finiteNumber(field(field(sampled, "interactionGlow"), "opacity"), 0);
    if (sampled.get("adaptiveForeground").kind == kObject)
        for (const char* scheme : {"lightMaterial", "darkMaterial"})
            finiteNumber(field(field(field(sampled, "adaptiveForeground"), scheme), "baseLevel"), 0);
    return sampled;
}
double numberOr(const PaintValue& value, double fallback) {
    return present(value) ? number(value) : fallback;
}

std::string idText(double id) {
    if (id == std::floor(id) && std::abs(id) < 9.0e15)
        return std::to_string(static_cast<long long>(id));
    return std::to_string(id);
}

uint32_t intern(const std::string& text) {
    return peach_paint_intern(text.data(), static_cast<int>(text.size()));
}

// liquid-glass.ts liquidGlassProgramKey: a number is its own key, and every
// other key a negative id of its own
double programKey(const std::string& key) {
    return -2.0 - intern(key);
}
double programKeyOfUndefined() { return -1; }
double programKey(const PaintValue& value) {
    if (value.kind == kNumber) return value.number;
    if (value.kind == kString) return programKey(value.text);
    return NAN;
}

// a config value as native/paint/glass_resolve.h lays its record out
const PaintValue& readPath(const PaintValue& value, const std::vector<std::string>& path) {
    static const PaintValue empty;
    const PaintValue* at = &value;
    for (const auto& key : path) {
        if (at->kind != kObject && at->kind != kArray) return empty;
        at = &at->get(key.c_str());
    }
    return *at;
}
int writeField(double* record, int at, const peach_glass_resolve::ConfigField& field,
               const PaintValue& value) {
    using Kind = peach_glass_resolve::ConfigField::Kind;
    if (field.kind == Kind::kEnum) {
        if (value.kind != kString) record[at] = NAN;
        else {
            const auto found = std::find(field.options.begin(), field.options.end(), value.text);
            record[at] = found == field.options.end() ? -1 : found - field.options.begin();
        }
        return at + 1;
    }
    if (field.kind == Kind::kKey) {
        record[at] = programKey(value);
        return at + 1;
    }
    if (field.kind == Kind::kList) {
        static const std::vector<PaintValue> none;
        const auto& items = value.kind == kArray ? value.elements : none;
        if (static_cast<int>(items.size()) > field.max) {
            std::string path;
            for (const auto& part : field.path) path += (path.empty() ? "" : ".") + part;
            const std::string message = "liquid glass " + path + " holds at most " +
                                        std::to_string(field.max) + " entries, got " +
                                        std::to_string(items.size());
            peach_fatal(message.c_str());
        }
        record[at] = static_cast<double>(items.size());
        int next = at + 1;
        static const PaintValue empty;
        for (int i = 0; i < field.max; ++i)
            for (const auto& item : field.items)
                next = writeField(record, next, item,
                                  i < static_cast<int>(items.size())
                                      ? readPath(items[i], item.path)
                                      : empty);
        return next;
    }
    for (int i = 0; i < field.width; ++i) {
        static const PaintValue empty;
        const PaintValue& item = value.kind == kArray
                                     ? (i < static_cast<int>(value.elements.size())
                                            ? value.elements[i]
                                            : empty)
                                     : i == 0 ? value : empty;
        record[at + i] = item.kind == kBoolean ? item.number : number(item);
    }
    return at + field.width;
}
void writeRecord(const PaintValue& config, double* record) {
    int at = 0;
    for (const auto& field : peach_glass_resolve::configFields())
        at = writeField(record, at, field, readPath(config, field.path));
}

using Record = std::vector<double>;
Record recordOf(const PaintValue& config) {
    Record record(kRecordLength);
    writeRecord(config, record.data());
    return record;
}
double& at(Record& record, Field field, int index = 0) {
    return record[fieldOffset(field) + index];
}
double get(const Record& record, Field field, int index = 0) {
    return record[fieldOffset(field) + index];
}
// the merge and shared probe fields, which a material takes over from another whole
void copyFields(Record& to, const Record& from, Field first, Field last) {
    const int start = fieldOffset(first);
    const int end = fieldOffset(last) + peach_glass_resolve::kFieldWidths[static_cast<int>(last)];
    std::copy(from.begin() + start, from.begin() + end, to.begin() + start);
}

// liquid-glass.ts LiquidGlassMerge
struct Merge {
    std::string key;
    double spacing = 0;
    int count = 0;
    double out[peach_glass_resolve::kMergeOutLength] = {};
    bool field = false;
    double fieldValues[4] = {};  // gaussian radius, from size, to size, progress
};
void writeMerge(Record& record, const Merge* merge) {
    const int start = fieldOffset(Field::MergeKey);
    const int members = fieldOffset(Field::MergeMembers);
    const int end = members + peach_glass_resolve::kFieldWidths[static_cast<int>(Field::MergeMembers)];
    std::fill(record.begin() + start, record.begin() + end, NAN);
    record[members] = merge ? merge->count : 0;
    if (!merge) return;
    at(record, Field::MergeKey) = programKey(merge->key);
    at(record, Field::MergeSpacing) = merge->spacing;
    at(record, Field::MergeBoundsX) = merge->out[0];
    at(record, Field::MergeBoundsY) = merge->out[1];
    at(record, Field::MergeBoundsW) = merge->out[2];
    at(record, Field::MergeBoundsH) = merge->out[3];
    at(record, Field::MergeCentreX) = merge->out[4];
    at(record, Field::MergeCentreY) = merge->out[5];
    if (merge->field) {
        at(record, Field::FieldRadius) = merge->fieldValues[0];
        at(record, Field::FieldFrom) = merge->fieldValues[1];
        at(record, Field::FieldTo) = merge->fieldValues[2];
        at(record, Field::FieldProgress) = merge->fieldValues[3];
    }
    std::copy_n(merge->out + 6, merge->count * 7, record.begin() + members + 1);
}
void writeProbe(Record& record, const double* probe) {
    at(record, Field::ProbeKey) = probe ? probe[0] : NAN;
    for (int i = 0; i < 5; ++i) at(record, Field::Probe, i) = probe ? probe[i + 1] : NAN;
}

struct Rect {
    double x = 0, y = 0, width = 0, height = 0, radius = 0;
};
// a swiftui circle sends this radius and draws inscribed in an oblong frame. a flag would fail on older engines
constexpr double kCircleRadius = 100000;

using Surface = peach_glass_resolve::Surface;

Surface mergeSurface(const Rect& box, const PaintValue& glass, std::span<const double> native) {
    Surface surface{{box.x, box.y, box.width, box.height, box.radius}, -1, {}};
    if (!native.empty()) {
        const double code = native[fieldOffset(Field::Material)];
        if (std::isfinite(code)) surface.material = static_cast<int>(code);
        const auto* tint = native.data() + fieldOffset(Field::GlassBodyTint);
        if (tint[3] > 0) std::copy_n(tint, 4, surface.tint.begin());
    } else {
        surface.material = materialCode(peach_paint::paintField(glass.get("material").text.c_str()));
        const auto& tint = glass.get("glassBodyTint").elements;
        if (tint.size() == 4 && number(tint[3]) > 0)
            for (int c = 0; c < 4; ++c) surface.tint[c] = number(tint[c]);
    }
    return surface;
}

std::optional<Merge> memberMerge(const std::vector<Surface>& members, int index, double spacing,
                                 double containerId) {
    Merge merge;
    const int count = peach_glass_resolve::memberMerge(members, index, spacing, merge.out);
    if (count == peach_glass_resolve::kMergeCrowded) {
        const std::string message = "glass container has " + idText(merge.out[0]) +
                                    " surfaces within its " + idText(spacing) +
                                    "pt spacing of one surface; the merge draws at most " +
                                    std::to_string(peach_glass_resolve::kMergeMembers);
        peach_fatal(message.c_str());
    }
    if (count < 0) return std::nullopt;
    merge.key = "glass-container-" + idText(containerId);
    merge.spacing = spacing;
    merge.count = count;
    return merge;
}
Merge foldedMerge(const std::string& key, double spacing, double outset, const Rect& rect,
                  const std::vector<Rect>& folded) {
    const double surface[4] = {rect.x, rect.y, rect.width, rect.height};
    std::vector<double> rects;
    for (const auto& r : folded) rects.insert(rects.end(), {r.x, r.y, r.width, r.height, r.radius});
    Merge merge;
    merge.key = key;
    merge.spacing = spacing;
    merge.count = peach_glass_resolve::foldedMerge(surface, rects.data(), folded.size(), outset,
                                                   merge.out);
    return merge;
}

using Material = std::shared_ptr<const PaintValue>;

bool sameMaterial(const PaintValue& a, const PaintValue& b) {
    if (a.kind != b.kind || a.text != b.text || a.elements.size() != b.elements.size() ||
        a.members.size() != b.members.size()) return false;
    if (a.number != b.number && !(std::isnan(a.number) && std::isnan(b.number))) return false;
    for (size_t index = 0; index < a.elements.size(); ++index)
        if (!sameMaterial(a.elements[index], b.elements[index])) return false;
    for (const auto& [field, item] : a.members)
        if (!sameMaterial(item, b.get(field))) return false;
    return true;
}

constexpr const char* glassFields[] = {"_liquidGlass", "_liquidGlassRect", "_liquidGlassSdf",
                                      "_liquidGlassOpacity", "_sdfDisplacement"};
constexpr int kDisplacementStyle = 4;

struct Values {
    int slot;
    int flags = 0;
    PaintValue client;
    double id() const { return peach_paint::policyInteger(slot, peach_scene::kTag); }
    double revision() const { return peach_paint::nodeFacts(slot).wireSubtreeRevision; }
    double width() const {
        const bool presented = (peach_paint::policyInteger(slot, peach_scene::kFlags) & peach_scene::kPresentedBox) != 0;
        return peach_paint::policyNumber(slot, presented ? peach_scene::kPresentedWidth : peach_scene::kWidth);
    }
    double height() const {
        const bool presented = (peach_paint::policyInteger(slot, peach_scene::kFlags) & peach_scene::kPresentedBox) != 0;
        return peach_paint::policyNumber(slot, presented ? peach_scene::kPresentedHeight : peach_scene::kHeight);
    }
    const PaintValue& style(int field) const {
        const auto name = glassFields[field];
        return flags & (1 << field) ? client.get(name) : peach_paint::policyStyle(slot, name);
    }
    const PaintValue& operator[](const char* name) const { return client.get(name); }
};

Values values(int slot, int fields) {
    Values out{slot, fields & peach_glass_author::kFrameInputs, {}};
#if !defined(PEACH_STANDALONE_PAINT) && !defined(PEACH_GUEST)
    for (size_t i = 0; i < std::size(glassFields); ++i) {
        if (!(fields & (1 << i))) continue;
        const auto* key = peach_paint::styleFacts(slot).key(peach_paint::paintField(glassFields[i]));
        if (key && ((key->flags & peach_paint::kKeyAccessor) ||
                    (!(key->flags & peach_paint::kKeySnapshot) && samplesClient(key->value))))
            out.flags |= 1 << i;
    }
#endif
    if (out.flags) out.client = paintGlassValues(slot, out.flags);
    return out;
}

// a container's id-carrying members and the poses their morph gives them
struct MorphMember {
    int slot = -1;
    std::string key;
    double x = 0, y = 0, width = 0, height = 0, radius = 0, translateX = 0, translateY = 0;
    Material material;
    Record native;  // the engine's glass record, which the style names only in part
    int tag = 0;
    bool materialize = false;
};
struct GlowSource {
    int slot = -1, tag = 0;
    double x = 0, y = 0;
};
struct Pose {
    double x, y, width, height, radius;
    int slot;  // -1 for a removed id
    std::string key;
    double translateX, translateY;
    Material material, materialFrom;
    double materialProgress, opacity;  // nan opacity: undefined
    Rect content;
    double contentBlur, contentOpacity;
    bool transition = false, fold = false;
    double startMs = NAN, progress = 1, foldX = 0, foldOpacity = 1;
    Record native;
    GlowSource glow;
};
struct Role {
    MorphMember member;
    Material materialFrom;
    GlowSource glow;
};
struct MorphState {
    double id = NAN;
    std::vector<MorphMember> members;
    std::vector<Role> roles;
    std::vector<std::pair<Material, int>> signatures;
    int nextSignature = 0;
};
std::unordered_map<int, MorphState> morphStates;

std::optional<std::vector<Pose>> morphPoses(int container, double containerId,
                                            const std::vector<MorphMember>& after, double spacing,
                                            const PaintValue& transaction, double now,
                                            double originX, double originY) {
    auto& state = morphStates[container];
    if (!(state.id == containerId)) state = MorphState{containerId};
    std::vector<std::pair<Material, int>> signatures;
    const auto signature = [&](const Material& value) {
        for (const auto& [prior, id] : signatures)
            if (sameMaterial(*prior, *value)) return id;
        int id = 0;
        for (const auto& [prior, priorId] : state.signatures)
            if (sameMaterial(*prior, *value)) { id = priorId; break; }
        if (!id) id = ++state.nextSignature;
        signatures.emplace_back(value, id);
        return id;
    };
    std::vector<double> rows;
    for (const auto& member : after)
        rows.insert(rows.end(), {static_cast<double>(intern(member.key)),
                                 static_cast<double>(signature(member.material)), member.x,
                                 member.y, member.width, member.height, member.radius,
                                 member.materialize ? 1.0 : 0.0});
    double* input = peach_glass_morph(0, 16 + rows.size());
    const auto& animation = transaction.get("animation");
    const auto& kind = animation.get("kind");
    const bool spring = kind.kind == kString && kind.text == "spring";
    const bool timing = kind.kind == kString && kind.text == "timing";
    const double head[16] = {
        static_cast<double>(container),
        containerId,
        transaction.kind != kUndefined ? 1.0 : 0.0,
        present(transaction.get("id")) ? 0.0 : 1.0,
        numberOr(transaction.get("id"), 0),
        static_cast<double>(after.size()),
        spacing,
        now,
        spring ? 0.0 : timing ? 1.0 : 2.0,
        spring ? numberOr(animation.get("response"), NAN)
               : timing ? numberOr(animation.get("duration"), NAN) : NAN,
        numberOr(animation.get("speed"), NAN),
        spring ? numberOr(animation.get("dampingFraction"), NAN) : NAN,
        numberOr(animation.get("delay"), NAN),
        originX,
        originY,
        numberOr(transaction.get("time"), now),
    };
    std::copy_n(head, 16, input);
    std::copy(rows.begin(), rows.end(), input + 16);
    const double* frames = peach_glass_morph(1, 0);
    const int count = frames[2];
    state.signatures = std::move(signatures);
    if (frames[0]) {
        std::vector<Role> roles;
        for (int i = 0; i < count; ++i) {
            const double* role = frames + 3 + i * 21;
            const int beforeIndex = role[0], afterIndex = role[1], materialIndex = role[2];
            const auto& destination = afterIndex >= 0 ? after[afterIndex] : state.members[beforeIndex];
            GlowSource glow;
            if (beforeIndex >= 0 && afterIndex >= 0) {
                const auto& source = state.members[beforeIndex];
                if (source.slot != destination.slot)
                    glow = {source.slot, source.tag, source.x + source.translateX, source.y + source.translateY};
            }
            roles.push_back({destination, materialIndex >= 0 ? state.members[materialIndex].material : nullptr,
                             glow});
        }
        state.roles = std::move(roles);
        state.members = after;
    }
    if (!frames[1]) {
        state.roles.clear();
        return std::nullopt;
    }
    std::vector<Pose> poses;
    for (int i = 0; i < count; ++i) {
        const Role& role = state.roles[i];
        const double* f = frames + 6 + i * 21;
        if (f[2] < 0.5 || f[3] < 0.5) continue;
        const MorphMember* live = nullptr;
        for (const auto& member : after)
            if (member.key == role.member.key) {
                live = &member;
                break;
            }
        const MorphMember& at = live ? *live : role.member;
        Pose pose{f[0], f[1], f[2], f[3], f[4], live ? live->slot : -1, role.member.key,
                  at.translateX, at.translateY, role.member.material,
                  role.materialFrom && f[10] < 1 ? role.materialFrom : nullptr, f[10], f[11],
                  {f[5], f[6], f[7], f[8], f[9]}, f[12], f[13]};
        pose.native = role.member.native;
        pose.glow = role.glow;
        if (!std::isnan(f[14])) {
            pose.transition = true;
            pose.startMs = f[14];
            pose.progress = f[15];
            if (!std::isnan(f[16])) {
                pose.fold = true;
                pose.foldX = f[16];
                pose.foldOpacity = f[17];
            }
        }
        poses.push_back(std::move(pose));
    }
    return poses;
}

// what a morphing member and an emptied container draw
struct Ghost {
    std::string key;
    double x, y, width, height, radius;
    Material material;
    std::optional<Merge> merge;
    double opacity;  // nan: undefined
    Record native = {};
};
struct MorphDraw {
    Rect rect;
    double radius = 0;
    Material materialFrom;
    double materialProgress = 1, opacity = NAN;
    GlowSource glow;
    std::vector<Ghost> ghosts;
    double extent[4] = {};
};
struct EmptyDraw {
    std::vector<Ghost> ghosts;
    double extent[4] = {};
};
std::unordered_map<int, MorphDraw> morphDraws;
std::unordered_map<int, EmptyDraw> emptyDraws;

// a container member's glass as it draws this frame, in the container's points
struct Member {
    int slot = -1;
    std::string key;
    Rect box;
    double id = -1, revision = 0, width = 0, height = 0;
};
struct Collected {
    double frame = -1;
    std::vector<Member> members;
    std::unordered_map<int, Merge> merges;
    std::unordered_map<int, Rect> unions;
};
double containerFrame = 0, containerTime = 0;
std::unordered_map<int, Collected> collected;

const std::vector<Member>& containerMembers(int container) {
    auto& cache = collected[container];
    if (cache.frame == containerFrame) return cache.members;
    const auto& own = peach_paint::policyStyle(container, "_glassContainer");
    const int containerId = peach_paint::policyInteger(container, peach_scene::kTag);
    const double* header = glassContainerMembers(container);
    const double pageX = header[0], pageY = header[1];
    const int count = header[2];
    const std::vector<double> rows(header + 3, header + 3 + count * 8);
    struct Found {
        MorphMember morph;
        bool id;
        double nodeId, revision, width, height;
    };
    std::vector<Found> found;
    for (int i = 0; i < count; ++i) {
        const double* row = rows.data() + i * 8;
        const int slot = row[0];
        const Values member = values(slot, 3);
        const auto& effect = peach_paint::policyStyle(slot, "_glassEffectId");
        const bool hasEffect = present(effect.get("id"));
        const auto effectText = [](const PaintValue& value) {
            return value.kind == kNumber ? idText(value.number) : value.text;
        };
        Found entry{{slot, hasEffect ? effectText(effect.get("namespaceId")) + '\x1f' +
                                       effectText(effect.get("id")) : std::string(), row[1], row[2],
                     row[3], row[4], row[5], row[6], row[7], nullptr},
                    hasEffect, member.id(), member.revision(), member.width(), member.height()};
        PaintValue material;
        const auto& glass = presentedMaterial(member.style(0), material);
        if (entry.id) {
            entry.morph.materialize = effect.get("materialize").truthy();
            entry.morph.material = std::make_shared<const PaintValue>(glass);
            const auto native = peach_core_scene::controllerGlass(slot);
            entry.morph.native.assign(native.begin(), native.end());
            entry.morph.tag = peach_paint::policyInteger(slot, peach_scene::kTag);
        } else if (const auto& rect = member.style(1); rect.kind == kObject) {
            auto& geometry = entry.morph;
            const auto& corners = glass.get("cornerRadii");
            double radius = numberOr(glass.get("cornerRadius"), 16);
            if (corners.kind == kArray) {
                radius = -INFINITY;
                for (const auto& corner : corners.elements)
                    radius = peach_js::max(radius, number(corner));
            }
            geometry.x += number(rect.get("x"));
            geometry.y += number(rect.get("y"));
            geometry.width = number(rect.get("width"));
            geometry.height = number(rect.get("height"));
            geometry.radius = peach_js::min(
                radius * (entry.height > 0 ? geometry.height / entry.height : 1),
                peach_js::min(geometry.width, geometry.height) / 2);
            peach_transform_translate(slot, entry.width, entry.height);
            const double baseX = peach_style_store::outputBuffer()[0];
            const double baseY = peach_style_store::outputBuffer()[1];
            peach_transform_translate(slot, geometry.width, geometry.height);
            geometry.translateX += peach_style_store::outputBuffer()[0] - baseX;
            geometry.translateY += peach_style_store::outputBuffer()[1] - baseY;
        } else if (auto& m = entry.morph; m.width != m.height &&
                   numberOr(glass.get("cornerRadius"), 16) == kCircleRadius) {
            const double side = std::min(m.width, m.height);
            m.x += (m.width - side) / 2;
            m.y += (m.height - side) / 2;
            m.width = m.height = side;
            m.radius = side / 2;
        }
        found.push_back(std::move(entry));
    }
    const double spacing = numberOr(own.get("spacing"), 0);
    std::vector<MorphMember> ids;
    for (const auto& member : found)
        if (member.id) ids.push_back(member.morph);
    const auto poses = morphPoses(container, containerId, ids, spacing,
                                  own.get("transaction"), containerTime, pageX,
                                  pageY);
    const auto poseOf = [&](int slot) -> const Pose* {
        if (!poses) return nullptr;
        for (const auto& pose : *poses)
            if (pose.slot == slot) return &pose;
        return nullptr;
    };
    struct ContentPose {
        std::string key;
        Rect content;
        double blur, opacity;
        Rect glass;
        bool transition, fold;
        double startMs, progress, foldX, foldOpacity;
    };
    std::vector<ContentPose> contentPoses;
    if (poses) {
        for (const auto& pose : *poses)
            contentPoses.push_back(
                {pose.key,
                 {pose.content.x + pose.translateX, pose.content.y + pose.translateY,
                  pose.content.width, pose.content.height, pose.content.radius},
                 pose.contentBlur, pose.contentOpacity,
                 {pose.x + pose.translateX, pose.y + pose.translateY, pose.width, pose.height,
                  pose.radius},
                 pose.transition, pose.fold, pose.startMs, pose.progress,
                 pose.fold ? pose.foldX + pose.translateX : 0, pose.foldOpacity});
    } else {
        for (const auto& member : found) {
            if (!member.id) continue;
            const auto& m = member.morph;
            const Rect glass{m.x + m.translateX, m.y + m.translateY, m.width, m.height, m.radius};
            contentPoses.push_back({m.key, glass, 0, 1, glass, false, false, NAN, 1, 0, 1});
        }
    }
    // a union draws the first member's shape in the bounds of the group.
    // each view keeps its own content geometry and morph identity.
    struct Union {
        size_t index;
        double originX, originY, radius;
        bool circle;
    };
    cache.unions.clear();
    std::unordered_map<std::string, Union> groups;
    std::vector<Member> members;
    for (const auto& member : found) {
        const Pose* pose = member.id ? poseOf(member.morph.slot) : nullptr;
        if (member.id && poses && !pose) continue;
        const auto& m = member.morph;
        const double x = pose ? pose->x : m.x, y = pose ? pose->y : m.y;
        const auto& effect = peach_paint::policyStyle(m.slot, "_glassEffectId");
        const auto& key = effect.get("union");
        if (key.kind == kString) {
            const auto [it, first] = groups.try_emplace(key.text, Union{
                members.size(), m.x + m.translateX, m.y + m.translateY,
                number(effect.get("radius")), effect.get("circle").truthy()});
            if (!first) {
                auto& box = members[it->second.index].box;
                const double left = x + m.translateX, top = y + m.translateY;
                const double right = std::max(box.x + box.width, left + (pose ? pose->width : m.width));
                const double bottom = std::max(box.y + box.height, top + (pose ? pose->height : m.height));
                box.x = std::min(box.x, left);
                box.y = std::min(box.y, top);
                box.width = right - box.x;
                box.height = bottom - box.y;
                cache.unions.emplace(m.slot, Rect{});
                continue;
            }
        }
        members.push_back({m.slot, member.id ? m.key : "static:" + idText(member.nodeId),
                           {x + m.translateX, y + m.translateY, pose ? pose->width : m.width,
                            pose ? pose->height : m.height, pose ? pose->radius : m.radius},
                           member.nodeId, member.revision, member.width, member.height});
    }
    for (const auto& [key, group] : groups) {
        auto& member = members[group.index];
        auto& box = member.box;
        const double side = std::min(box.width, box.height);
        if (group.circle) {
            box.x += (box.width - side) / 2;
            box.y += (box.height - side) / 2;
            box.width = box.height = side;
        }
        box.radius = std::min(group.radius, side / 2);
        cache.unions.emplace(member.slot, Rect{box.x - group.originX, box.y - group.originY,
                                               box.width, box.height, box.radius});
    }
    std::vector<const Pose*> ghosts;
    std::vector<Member> ghostBoxes;
    if (poses)
        for (const auto& pose : *poses)
            if (pose.slot < 0) {
                ghosts.push_back(&pose);
                ghostBoxes.push_back({-1, pose.key,
                                      {pose.x + pose.translateX, pose.y + pose.translateY,
                                       pose.width, pose.height, pose.radius}});
            }
    std::vector<Member> extentBoxes = members;
    extentBoxes.insert(extentBoxes.end(), ghostBoxes.begin(), ghostBoxes.end());
    std::vector<int> ghostIndex(ghosts.size(), -1);
    for (size_t i = 0; i < ghosts.size(); ++i)
        if (std::isnan(ghosts[i]->opacity)) {
            ghostIndex[i] = members.size();
            members.push_back(ghostBoxes[i]);
        }
    double extent[4] = {};
    if (poses) {
        const double outset = spacing / 4 + kDefaultCapturePadding;
        double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
        for (const auto& box : extentBoxes) {
            left = peach_js::min(left, box.box.x);
            top = peach_js::min(top, box.box.y);
            right = peach_js::max(right, box.box.x + box.box.width);
            bottom = peach_js::max(bottom, box.box.y + box.box.height);
        }
        left -= outset;
        top -= outset;
        right += outset;
        bottom += outset;
        extent[0] = left;
        extent[1] = top;
        extent[2] = right - left;
        extent[3] = bottom - top;
    }
    cache.merges.clear();
    std::vector<Surface> surfaces;
    if (members.size() > 1) {
        surfaces.reserve(members.size());
        for (const auto& member : members) {
            if (member.slot < 0) break;
            surfaces.push_back(mergeSurface(member.box, peach_paint::policyStyle(member.slot, "_liquidGlass"),
                                            peach_core_scene::controllerGlass(member.slot)));
        }
        for (size_t i = 0; i < ghosts.size(); ++i)
            if (ghostIndex[i] >= 0)
                surfaces.push_back(mergeSurface(ghostBoxes[i].box, *ghosts[i]->material, ghosts[i]->native));
        for (size_t i = 0; i < members.size(); ++i) {
            if (members[i].slot < 0) continue;
            if (auto merge = memberMerge(surfaces, i, spacing, containerId))
                cache.merges.emplace(members[i].slot, std::move(*merge));
        }
    }
    if (poses) {
        if (found.empty() && !ghosts.empty()) {
            EmptyDraw draw;
            std::copy_n(extent, 4, draw.extent);
            for (size_t i = 0; i < ghosts.size(); ++i)
                draw.ghosts.push_back({ghosts[i]->key, ghostBoxes[i].box.x, ghostBoxes[i].box.y,
                                       ghosts[i]->width, ghosts[i]->height, ghosts[i]->radius,
                                       ghosts[i]->material, std::nullopt, ghosts[i]->opacity,
                                       ghosts[i]->native});
            emptyDraws[container] = std::move(draw);
        }
        bool owned = false;
        for (const auto& member : found) {
            if (!member.id) continue;
            const auto& m = member.morph;
            const Pose* pose = poseOf(m.slot);
            const double originX = m.x + m.translateX, originY = m.y + m.translateY;
            MorphDraw draw;
            if (pose) {
                draw.rect = {pose->x - m.x, pose->y - m.y, pose->width, pose->height};
                draw.radius = pose->radius;
                draw.materialFrom = pose->materialFrom;
                draw.materialProgress = pose->materialProgress;
                draw.opacity = pose->opacity;
                draw.glow = {pose->glow.slot, pose->glow.tag, pose->glow.x - originX, pose->glow.y - originY};
            }
            if (!owned)
                for (size_t i = 0; i < ghosts.size(); ++i) {
                    const Rect& box = ghostBoxes[i].box;
                    draw.ghosts.push_back(
                        {ghosts[i]->key, box.x - originX, box.y - originY, box.width, box.height,
                         box.radius, ghosts[i]->material,
                         ghostIndex[i] < 0
                             ? std::nullopt
                             : memberMerge(surfaces, ghostIndex[i], spacing, containerId),
                         ghosts[i]->opacity, ghosts[i]->native});
                }
            draw.extent[0] = extent[0] - originX;
            draw.extent[1] = extent[1] - originY;
            draw.extent[2] = extent[2];
            draw.extent[3] = extent[3];
            morphDraws[m.slot] = std::move(draw);
            owned = true;
        }
    }
    // the record native/paint/glass_container.h reads
    std::vector<double> record;
    int effects = 0;
    for (const auto& member : found) {
        if (!member.id) continue;
        const auto& m = member.morph;
        record.insert(record.end(), {static_cast<double>(m.slot),
                                     static_cast<double>(intern(m.key)), member.revision,
                                     m.x + m.translateX, m.y + m.translateY});
        ++effects;
    }
    record.insert(record.begin(), {static_cast<double>(effects),
                                   static_cast<double>(contentPoses.size())});
    for (const auto& pose : contentPoses)
        record.insert(record.end(),
                      {static_cast<double>(intern(pose.key)), pose.content.x, pose.content.y,
                       pose.content.width, pose.content.height, pose.content.radius, pose.blur,
                       pose.opacity, pose.glass.x, pose.glass.y, pose.glass.width,
                       pose.glass.height, pose.glass.radius,
                       pose.transition ? pose.startMs : NAN, pose.transition ? pose.progress : 1,
                       pose.fold ? 1.0 : 0.0, pose.fold ? pose.foldX : 0,
                       pose.fold ? pose.foldOpacity : 1});
    record.insert(record.end(), extent, extent + 4);
    paintInputRecord() = std::move(record);
    const bool mixed = std::any_of(surfaces.begin(), surfaces.end(), [&](const auto& surface) {
        return surface.material != surfaces[0].material;
    });
    peach_paint_glass_author(container, poses ? 1 : 0,
                             (emptyDraws.count(container) ? 1 : 0) |
                             (cache.merges.empty() ? 0 : 2) | (mixed ? 4 : 0));
    cache.frame = containerFrame;
    cache.members = std::move(members);
    return cache.members;
}

// the open program's input block, cleared, then the values
void command(int kind, double x, double y, double w, double h,
             std::initializer_list<double> values = {}) {
    double* input = peach_glass_program_input();
    std::fill_n(input, kInputLength, 0);
    std::copy(values.begin(), values.end(), input);
    peach_glass_program_op(kind, x, y, w, h);
}

void beginProgram(int slot, double id, double w, double h, double x, double y, bool fixed,
                  const Rect* rect, const PaintValue* rectMerge, double capturePadding) {
    double* input = peach_glass_program_input();
    std::fill_n(input, kInputLength, 0);
    if (rect) {
        static const std::vector<PaintValue> none;
        const auto& members = rectMerge && rectMerge->get("members").kind == kArray
                                  ? rectMerge->get("members").elements
                                  : none;
        const double head[7] = {rect->x, rect->y, rect->width, rect->height,
                                rectMerge ? numberOr(rectMerge->get("spacing"), 0) : 0,
                                static_cast<double>(members.size()), capturePadding};
        std::copy_n(head, 7, input);
        for (size_t i = 0; i < members.size(); ++i) {
            const auto& m = members[i];
            input[7 + i * 4] = number(m.get("x"));
            input[8 + i * 4] = number(m.get("y"));
            input[9 + i * 4] = number(m.get("width"));
            input[10 + i * 4] = number(m.get("height"));
        }
    }
    peach_glass_program_begin(slot, id, id, w, h, x, y, fixed ? 1 : 0, rect ? 1 : 0);
}
void endProgram() {
    peach_glass_program_end();
}

// the traits a material resolves under: dark, reduce transparency, increase
// contrast and the tint amount
struct Traits {
    bool dark = false, reduceTransparency = false, increaseContrast = false;
    double tintAmount = 0.5;
};
Traits traitsOf(const PaintValue& value) {
    const auto& t = value.get("traits");
    const auto element = [&](int i) {
        return i < static_cast<int>(t.elements.size()) ? number(t.elements[i]) : NAN;
    };
    return {element(0) == 1, element(1) == 1, element(2) == 1, element(3)};
}

// glass-material.ts glassMaterialDraws
bool drawsMaterial(double material, double tint, const Traits& traits) {
    return material >= 0 && (std::isnan(tint) || tint == 0) &&
           !traits.reduceTransparency && !traits.increaseContrast &&
           (material != 0 || traits.tintAmount == 0.5);
}
bool drawsMaterial(const Record& record, const Traits& traits) {
    const double material = get(record, Field::Material);
    const double tint = get(record, Field::GlassTint, 3);
    return drawsMaterial(material, tint, traits);
}
bool darkScheme(const Record& record, const Traits& traits) {
    const double scheme = get(record, Field::ColorScheme);
    return scheme == 2 || (scheme == 0 && traits.dark);
}
// liquid-glass.ts liquidGlassCapturePadding
double capturePadding(const Record& record, double width, double height) {
    const double material = get(record, Field::Material);
    const double intensity = get(record, Field::InteractionIntensity);
    const double padding = get(record, Field::CapturePadding);
    return peach_paint_glass_query(5, std::isnan(material) ? -2 : material, width, height,
                                   std::isnan(intensity) ? 1 : intensity,
                                   std::isnan(padding) ? kDefaultCapturePadding : padding);
}

struct Tenant {
    double surface = 0, image = 0, scale = 1;
};

// liquid-glass.ts publishLiquidGlassMaterial
void paintMaterial(Record& record, const Traits& traits, double x, double y, double w, double h,
                   double key, bool numberedKey, const Tenant* tenant, bool layered,
                   double motionSlot, bool keyed = true) {
    std::copy(record.begin(), record.end(), glassConfigRecord);
    const bool material = drawsMaterial(record, traits);
    const bool merged = !std::isnan(get(record, Field::MergeKey)) ||
                        !std::isnan(get(record, Field::MergeSpacing));
    const int flags = (darkScheme(record, traits) ? 1 : 0) | (material ? 2 : 0) |
                      (traits.reduceTransparency ? 4 : 0) | (traits.increaseContrast ? 8 : 0) |
                      (numberedKey ? 16 : 0) | (keyed ? 32 : 0) | (layered ? 64 : 0);
    const int resolved = peach_glass_config_resolve(
        x, y, w, h, flags, traits.tintAmount, tenant ? tenant->surface : 0,
        tenant ? tenant->image : 0, tenant ? tenant->scale : 1, motionSlot,
        merged || material ? 0 : key);
    if (resolved == peach_glass_resolve::kSidebarAppearance)
        peach_fatal("sidebar glass requires its measured light appearance and standard contrast "
                    "and transparency traits");
    if (resolved == peach_glass_resolve::kMissingEffects)
        peach_fatal("native liquid glass effects were not initialized");
    if (resolved < 0) peach_fatal("missing glass prewarm step");
}

int drawAdHoc(Record& config, const Traits& traits, const PaintValue& key,
              const std::vector<PaintValue>& surface, const Tenant* tenant,
              double x, double y, double width, double height) {
    const double id = key.kind == kNumber ? key.number : 0;
    peach_glass_program_begin(-1, id, id, width, height, 0, 0, 0, 0);
    paintMaterial(config, traits, x, y, width, height,
                  key.kind == kUndefined ? programKeyOfUndefined() : programKey(key),
                  key.kind == kNumber, tenant, false, -1, key.kind != kUndefined);
    peach_glass_program_end();
    peach_glass_program_frame(reinterpret_cast<SkSurface*>(static_cast<uintptr_t>(number(surface[1]))),
                              number(surface[2]), number(surface[3]), surface.size() == 5 ? number(surface[4]) : frameTime);
    auto* canvas = reinterpret_cast<SkCanvas*>(static_cast<uintptr_t>(number(surface[0])));
    return peach_glass_program_draw(canvas, -1, id, 0, 0, width, height, 0, 0);
}

int prewarmShapeCount(const PaintValue& config) {
    return numberOr(config.get("capturePadding"), kDefaultCapturePadding) <= 64 ? 3 : 1;
}

// the removed ids a container with no live member paints out, as commands of
// the open program
void publishEmptyMorph(int container, double id, const Traits& traits, double x, double y) {
    const auto found = emptyDraws.find(container);
    if (found == emptyDraws.end()) return;
    for (const auto& ghost : found->second.ghosts) {
        const double rx = x + ghost.x, ry = y + ghost.y;
        Record material = ghost.native.empty() ? recordOf(*ghost.material) : ghost.native;
        const double pad = capturePadding(material, ghost.width, ghost.height);
        command(7, rx, ry, ghost.width, ghost.height,
                {std::isnan(ghost.opacity) ? 1 : ghost.opacity, pad, 1, 1});
        at(material, Field::Materialization) = ghost.opacity;
        at(material, Field::CornerRadius) = ghost.radius;
        paintMaterial(material, traits, rx, ry, ghost.width, ghost.height,
                      programKey(idText(id) + ":ghost:" + ghost.key), false, nullptr, true, -1);
        command(2, rx, ry, ghost.width, ghost.height);
    }
}
void publishEmptyProgram(int slot, double id, const Traits& traits, double x, double y) {
    beginProgram(slot, id, 0, 0, x, y, true, nullptr, nullptr, kDefaultCapturePadding);
    publishEmptyMorph(slot, id, traits, x, y);
    endProgram();
}

bool takesAnimatedParameters(const PaintValue& glass, const PaintValue& rect, bool sdf) {
    if (!glass.truthy() || sdf || glass.get("material").text == "slider-thumb" ||
        glass.get("clipToStyleCorners").truthy() || glass.get("outerRim").truthy()) return false;
    if (!rect.truthy()) return true;
    if (glass.get("shapeArrow").truthy()) return false;
    const auto& merge = rect.get("merge");
    if (!merge.truthy()) return true;
    const auto& probe = glass.get("sharedMaterialProbe");
    if (probe.truthy() && !probe.get("absolute").truthy()) return false;
    const auto& members = merge.get("members").elements;
    if (members.size() > peach_glass_resolve::kMergeMembers ||
        !(number(merge.get("spacing")) > 0)) return false;
    for (const auto& member : members) {
        if (!(number(member.get("width")) > 0 && number(member.get("height")) > 0)) return false;
        for (const char* field : {"x", "y", "width", "height"})
            if (!std::isfinite(number(member.get(field)))) return false;
    }
    return true;
}

Rect shapeOf(const PaintValue& shape) {
    return {number(shape.get("x")), number(shape.get("y")), number(shape.get("width")),
            number(shape.get("height")), number(shape.get("radius"))};
}

// what the last author leaves a javascript draw to request: whether a covered
// flattening moves, the glass box, whether a morph poses it and the morph's extent
// the slot's glass program at x, y
void authorAt(int slot, double x, double y) {
    const auto native = peach_core_scene::controllerGlass(slot);
    const Values v = values(slot, native.empty() ? 15 | peach_glass_author::kFrameInputs :
                            4 | peach_glass_author::kFrameInputs);
    const auto configRecord = [&](const PaintValue& glass) {
        return native.empty() ? recordOf(glass) : Record(native.begin(), native.end());
    };
    PaintValue material;
    const auto& glass = presentedMaterial(v.style(0), material);
    const Traits traits = traitsOf(v.client);
    if (native.empty() && !present(glass)) {
        containerMembers(slot);
        publishEmptyProgram(slot, v.id(), traits, x, y);
        return;
    }
    const double w = v.width(), h = v.height();
    const int borderSlot = numberOr(v["border"], -1);
    peach_border_read(borderSlot, traits.dark);
    const double* borderValues = peach_style_store::outputBuffer();
    const double borderRadii[] = {borderValues[0], borderValues[1], borderValues[2], borderValues[3]};
    const int border = borderValues[peach_style_store::kOutSquircle] ||
                       borderValues[peach_style_store::kOutContinuousCorners] ? borderSlot : -1;
    const auto& prewarm = v["prewarm"].elements;
    if (prewarm.size() == 5 && w > 0 && h > 0) {
        Record config = configRecord(glass);
        if (get(config, Field::MaterialStyleCorners) == 1 && drawsMaterial(config, traits)) {
            double radius = -INFINITY;
            for (int index = 0; index < 4; ++index) {
                const double corner = borderRadii[index];
                at(config, Field::CornerRadii, index) = corner;
                radius = peach_js::max(radius, corner);
            }
            at(config, Field::CornerRadius) = radius;
        }
        const double pad = capturePadding(config, w, h);
        drawAdHoc(config, traits, {}, prewarm, nullptr, pad, pad, w, h);
    }
    // the container merge also poses this frame's glassEffectID morph
    std::optional<Merge> containerMerge;
    std::optional<Rect> unionRect;
    int containerTag;
    const int containerSlot = glassContainerOwner(slot, &containerTag);
    if (containerSlot >= 0) {
        containerMembers(containerSlot);
        const auto& container = collected.at(containerSlot);
        if (auto it = container.unions.find(slot); it != container.unions.end()) {
            if (it->second.width <= 0 || it->second.height <= 0) {
                publishEmptyProgram(slot, v.id(), traits, x, y);
                return;
            }
            unionRect = it->second;
        }
        if (auto it = container.merges.find(slot); it != container.merges.end())
            containerMerge = it->second;
    }
    const double flattening = peach_paint::coveredGlassFlattening(slot, number(v["now"]));
    Record config = configRecord(glass);
    const auto morphFound = morphDraws.find(slot);
    const MorphDraw* morph = morphFound == morphDraws.end() ? nullptr : &morphFound->second;
    const auto& sdf = v.style(2);
    const auto& authoredRect = v.style(1);
    std::optional<Rect> first, second;
    if (present(sdf)) {
        first = shapeOf(sdf.get("first"));
        second = shapeOf(sdf.get("second"));
    }
    std::optional<Rect> glassRect;
    const PaintValue* rectMerge = nullptr;
    if (first) glassRect = first;
    else if (unionRect) glassRect = unionRect;
    else if (morph) glassRect = morph->rect;
    else if (authoredRect.kind == kObject) {
        glassRect = shapeOf(authoredRect);
        if (authoredRect.get("merge").truthy()) rectMerge = &authoredRect.get("merge");
    } else if (w != h && get(config, Field::CornerRadius) == kCircleRadius) {
        const double side = std::min(w, h);
        glassRect = Rect{(w - side) / 2, (h - side) / 2, side, side, side / 2};
    }
    std::optional<Merge> merge;
    if (first) {
        merge = foldedMerge("glass-sdf-" + idText(v.id()), 0, 0, *first, {*second});
        const auto& transition = sdf.get("materialTransition");
        merge->field = true;
        merge->fieldValues[0] = number(sdf.get("gaussianRadius"));
        merge->fieldValues[1] = number(transition.get("fromSize"));
        merge->fieldValues[2] = number(transition.get("toSize"));
        merge->fieldValues[3] = number(transition.get("progress"));
    } else if (rectMerge) {
        // glassRectMerge: the shapes a drive folds into the material
        const double spacing = number(rectMerge->get("spacing"));
        std::vector<Rect> folded;
        for (const auto& member : rectMerge->get("members").elements) {
            Rect r = shapeOf(member);
            if (!(r.width > 0 && r.height > 0)) continue;
            if (folded.size() == peach_glass_resolve::kMergeMembers) break;
            r.radius = peach_js::min(r.width, r.height) / 2;
            folded.push_back(r);
        }
        if (spacing > 0 && glassRect->width > 0 && glassRect->height > 0 && !folded.empty())
            merge = foldedMerge("glass-merge-" + idText(v.id()), spacing, spacing / 4, *glassRect,
                                folded);
    } else {
        merge = containerMerge;
    }
    const double rectScale = glassRect && h > 0 ? glassRect->height / h : 1;
    const double gx = glassRect ? x + glassRect->x : x, gy = glassRect ? y + glassRect->y : y;
    const double gw = glassRect ? glassRect->width : w, gh = glassRect ? glassRect->height : h;
    const double radii[] = {borderRadii[0] * rectScale, borderRadii[1] * rectScale,
                            borderRadii[2] * rectScale, borderRadii[3] * rectScale};
    const auto squircle = [&] {
        return border < 0 ? -1.0
                          : peach_style_store::borderSquircleShape(border, 0, radii, gw, gh, traits.dark);
    };
    if (glassRect) {
        if (!first) at(config, Field::Materialization) = morph ? morph->opacity : NAN;
        const double authoredRadius = get(config, Field::CornerRadius);
        at(config, Field::CornerRadius) =
            first ? first->radius : unionRect ? unionRect->radius
                  : morph ? morph->radius
                          : (std::isnan(authoredRadius) ? 16 : authoredRadius) * rectScale;
    }
    const double pad = capturePadding(config, gw, gh);
    // the members of one container share one material decision, read over all of them
    if (merge) {
        writeMerge(config, &*merge);
        if (!present(glass.get("sharedMaterialProbe"))) {
            const double probe[6] = {programKey(merge->key), merge->out[0], merge->out[1],
                                     merge->out[2], merge->out[3], NAN};
            writeProbe(config, probe);
        }
    }
    const bool animatedParameters = !morph && !unionRect && takesAnimatedParameters(glass, authoredRect, present(sdf));
    const double authoredPadding = get(config, Field::CapturePadding);
    beginProgram(slot, v.id(), w, h, x, y, glassRect.has_value(),
                 glassRect && animatedParameters ? &*glassRect : nullptr, rectMerge,
                 std::isnan(authoredPadding) ? kDefaultCapturePadding : authoredPadding);
    const auto seededLayer = [&](double opacity, double lx, double ly, double lw, double lh) {
        command(7, lx, ly, lw, lh, {opacity, pad, 1, 1});
    };
    const auto& tenantValue = v["tenant"];
    Tenant tenantSource;
    const bool tenant = tenantValue.kind == kArray && tenantValue.elements.size() == 3;
    if (tenant)
        tenantSource = {number(tenantValue.elements[2]), number(tenantValue.elements[0]),
                        number(tenantValue.elements[1])};
    const bool drawsGlass = !glassRect || (gw > 0 && gh > 0);
    if (!drawsGlass) {
        const auto& colors = glass.get("adaptiveForeground");
        if (present(colors)) {
            const auto& light = colors.get("lightMaterial");
            const auto& darkMaterial = colors.get("darkMaterial");
            command(10, x, y, w, h,
                    {gx - x, gy - y, number(light.get("baseLevel")),
                     number(light.get("levelLumaSlope")), number(light.get("chromaGain")),
                     number(darkMaterial.get("baseLevel")),
                     number(darkMaterial.get("levelLumaSlope")),
                     number(darkMaterial.get("chromaGain")), 1});
        } else {
            command(10, x, y, w, h, {gx - x, gy - y, 0, 0, 0, 0, 0, 0, 0});
        }
    } else {
        const double materialOpacity =
            numberOr(v.style(3), 1) * (morph && !std::isnan(morph->opacity) ? morph->opacity : 1);
        const bool materialLayer = materialOpacity < 1;
        command(11, gx, gy, gw, gh, {materialOpacity, pad, 1, 1});
        const bool cornered = get(config, Field::MaterialStyleCorners) == 1 &&
                              drawsMaterial(config, traits);
        const bool clip = glass.get("clipToStyleCorners").truthy();
        if (clip && !cornered)
            command(1, gx, gy, gw, gh, {radii[0], radii[1], radii[2], radii[3], squircle()});
        const Tenant* source = tenant ? &tenantSource : nullptr;
        if (morph && morph->materialFrom) {
            seededLayer(1, gx, gy, gw, gh);
            Record from = recordOf(*morph->materialFrom);
            at(from, Field::CornerRadius) = get(config, Field::CornerRadius);
            copyFields(from, config, Field::MergeKey, Field::MergeMembers);
            copyFields(from, config, Field::ProbeKey, Field::Probe);
            paintMaterial(from, traits, gx, gy, gw, gh, programKey(idText(v.id()) + ":from"), false,
                          source, true, slot);
            command(7, gx, gy, gw, gh, {morph->materialProgress, 0, 0, 0});
            paintMaterial(config, traits, gx, gy, gw, gh, v.id(), true, source, true, slot);
            command(2, gx, gy, gw, gh);
            command(2, gx, gy, gw, gh);
        } else if (cornered) {
            Record corners = config;
            for (int i = 0; i < 4; ++i)
                at(corners, Field::CornerRadii, i) = radii[i];
            at(corners, Field::CornerRadius) = peach_js::max(
                peach_js::max(radii[0], radii[1]), peach_js::max(radii[2], radii[3]));
            paintMaterial(corners, traits, gx, gy, gw, gh, v.id(), true, source, materialLayer,
                          slot);
        } else {
            paintMaterial(config, traits, gx, gy, gw, gh, v.id(), true, source, materialLayer,
                          slot);
        }
        if (clip && !cornered) command(2, gx, gy, gw, gh);
        if (!std::isnan(get(config, Field::OuterRim)) && !cornered) {
            const int scheme = darkScheme(config, traits);
            command(5, gx, gy, gw, gh,
                    {get(config, Field::OuterRim), get(config, Field::OuterRim, 1 + scheme),
                     get(config, Field::OuterRim, 3 + scheme), radii[0], radii[1], radii[2],
                     radii[3], squircle()});
        }
        command(12, gx, gy, gw, gh);
    }
    if (morph) {
        const bool probed = !std::isnan(get(config, Field::ProbeKey)) ||
                            present(glass.get("sharedMaterialProbe"));
        for (const auto& ghost : morph->ghosts) {
            const double rx = x + ghost.x, ry = y + ghost.y;
            const bool faded = !std::isnan(ghost.opacity);
            if (faded) seededLayer(ghost.opacity, rx, ry, ghost.width, ghost.height);
            Record material = ghost.native.empty() ? recordOf(*ghost.material) : ghost.native;
            at(material, Field::Materialization) = ghost.opacity;
            at(material, Field::CornerRadius) = ghost.radius;
            writeMerge(material, ghost.merge ? &*ghost.merge : nullptr);
            copyFields(material, config, Field::ProbeKey, Field::Probe);
            if (probed) {
                at(material, Field::Probe, 0) += gx - rx;
                at(material, Field::Probe, 1) += gy - ry;
            }
            paintMaterial(material, traits, rx, ry, ghost.width, ghost.height,
                          programKey(idText(v.id()) + ":ghost:" + ghost.key), false, nullptr,
                          faded, -1);
            if (faded) command(2, gx, gy, gw, gh);
        }
    }
    if (peach_paint::policyStyle(slot, "_glassContainer").truthy()) {
        containerMembers(slot);
        publishEmptyMorph(slot, v.id(), traits, x, y);
    }
    endProgram();
    if (drawsGlass)
        peach_glass_publish(slot, flattening, glass.get("backdropSource").text == "tenant");
}

}  // namespace

int materialCode(uint32_t hash) {
    static const auto codes = [] {
        std::unordered_map<uint32_t, int> result;
        for (const auto& field : peach_glass_resolve::configFields()) {
            if (field.path.size() != 1 || field.path[0] != "material") continue;
            for (size_t i = 0; i < field.options.size(); ++i)
                result.emplace(peach_paint::paintField(field.options[i].c_str()), i);
            break;
        }
        return result;
    }();
    const auto found = codes.find(hash);
    return found == codes.end() ? -1 : found->second;
}

void author(int slot) { authorAt(slot, 0, 0); }

bool displacement(int slot, double width, double height, double (&out)[13]) {
    const auto sampled = values(slot, 1 << kDisplacementStyle);
    const auto& style = sampled.style(kDisplacementStyle);
    const auto& rest = style.get("capsuleRestHeight");
    if (present(rest)) {
        const double lift = height - number(rest);
        if (lift <= 0) return false;
        const double side = std::min(width, height);
        const double capsule[] = {0, 0, width, height, side / 2, 0, 0, 0, 0, 0, side / 5, -lift, 0};
        std::copy_n(capsule, 13, out);
        return true;
    }
    int i = 0;
    for (const auto* name : {"first", "second"}) {
        const auto& shape = style.get(name);
        for (const auto* key : {"x", "y", "width", "height", "radius"})
            out[i++] = number(shape.get(key));
    }
    for (const auto* key : {"height", "amount", "gaussianRadius"})
        out[i++] = number(style.get(key));
    return true;
}

bool materialDraws(int slot) {
    const auto native = peach_core_scene::controllerGlass(slot);
    if (!native.empty()) {
        const auto& policy = peach_paint::policyContext;
        return drawsMaterial(native[fieldOffset(Field::Material)], native[fieldOffset(Field::GlassTint) + 3],
                             {policy.dark, policy.reduceTransparency, policy.increaseContrast,
                              policy.glassTintAmount});
    }
    const auto& glass = peach_paint::policyStyle(slot, "_liquidGlass");
    const auto& material = glass.get("material");
    if (material.kind != peach_paint::kString) return false;
    const auto& tint = glass.get("glassTint");
    const auto& policy = peach_paint::policyContext;
    return drawsMaterial(materialCode(peach_paint::paintField(material.text.c_str())),
                         tint.elements.size() > 3 ? number(tint.elements[3]) : NAN,
                         {policy.dark, policy.reduceTransparency, policy.increaseContrast,
                          policy.glassTintAmount});
}

const peach_core_scene::InteractiveGlassGlow* carriedGlow(int slot, double (&shape)[5],
                                                          double (&origin)[2]) {
    const auto found = morphDraws.find(slot);
    if (found == morphDraws.end()) return nullptr;
    const auto& draw = found->second;
    const auto* source = peach_core_scene::controllerAppearanceAt(draw.glow.slot);
    if (!source || !source->glow() ||
        peach_paint::policyInteger(draw.glow.slot, peach_scene::kTag) != draw.glow.tag) return nullptr;
    const auto& rect = draw.rect;
    const double values[]{rect.x, rect.y, rect.width, rect.height, draw.radius};
    std::copy_n(values, 5, shape);
    origin[0] = draw.glow.x;
    origin[1] = draw.glow.y;
    return &*source->glow();
}

void retireContainer(int slot) {
    morphStates.erase(slot);
    emptyDraws.erase(slot);
    collected.erase(slot);
}

void retire(int slot) {
    retireContainer(slot);
    morphDraws.erase(slot);
}

double drawValue(int slot, const PaintValue& staged, double a, double b, double c, double d) {
    if (slot == -4) return prewarmShapeCount(staged);
    if (slot == -2) {
        double padding = kDefaultCapturePadding;
        for (const auto& config : staged.elements)
            padding = peach_js::max(padding, numberOr(config.get("capturePadding"),
                                                      kDefaultCapturePadding));
        return padding;
    }
    const auto& policy = peach_paint::policyContext;
    const Traits traits = {policy.dark, policy.reduceTransparency, policy.increaseContrast,
                           policy.glassTintAmount};
    if (slot == -3) {
        auto* source = reinterpret_cast<SkSurface*>(
            static_cast<uintptr_t>(number(staged.get("source"))));
        const double dpr = std::isfinite(a) && a > 0 ? a : 1;
        const auto& configs = staged.get("configs").elements;
        double padding = kDefaultCapturePadding;
        for (const auto& config : configs)
            padding = peach_js::max(padding, numberOr(config.get("capturePadding"),
                                                      kDefaultCapturePadding));
        auto probe = source->makeSurface(SkImageInfo::Make(
            std::ceil((160 + padding * 2) * dpr), std::ceil((96 + padding * 2) * dpr),
            source->imageInfo().colorType(), kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
        if (!probe) return 0;
        auto* canvas = probe->getCanvas();
        constexpr double prewarmId = -1;
        std::vector<PaintValue> surface(4);
        const double lanes[] = {double(reinterpret_cast<uintptr_t>(canvas)),
            double(reinterpret_cast<uintptr_t>(probe.get())), prewarmId, dpr};
        for (size_t i = 0; i < surface.size(); ++i) {
            surface[i].kind = kNumber;
            surface[i].number = lanes[i];
        }
        constexpr double shapes[][3] = {{16, 16, 0}, {40, 40, 0}, {120, 36, 48}};
        for (size_t i = 0; i < configs.size(); ++i) {
            canvas->clear(SK_ColorTRANSPARENT);
            Record config = recordOf(configs[i]);
            PaintValue key;
            key.kind = kString;
            key.text = "prewarm:" + std::to_string(i);
            for (int shape = 0; shape < prewarmShapeCount(configs[i]); ++shape) {
                if (b >= 0 && shape != b) continue;
                const auto& [width, height, y] = shapes[shape];
                drawAdHoc(config, traits, key, surface, nullptr, padding, padding + y, width, height);
            }
        }
        (void)c;
        glassFrameLifecycle(2, probe.get(), prewarmId, 1, 0);
        return 1;
    }
    const auto& surface = staged.get("surface").elements;
    if (surface.size() < 4) return 0;
    PaintValue sampled;
    auto config = recordOf(presentedMaterial(staged.get("config"), sampled));
    const auto& source = staged.get("tenant");
    const Tenant tenant{numberOr(source.get("surface"), 0),
                        numberOr(source.get("image"), 0),
                        numberOr(source.get("scale"), 1)};
    return drawAdHoc(config, traits, staged.get("key"), surface,
                     tenant.image ? &tenant : nullptr, a, b, c, d);
}

double query(int operation, int slot, double a, double b, double c, double d) {
    switch (operation) {
        case 8: {
            static double tint = NAN;
            static int flags = -1;
            static double epoch = 0;
            if (slot != flags || !(a == tint || (std::isnan(a) && std::isnan(tint)))) {
                flags = slot;
                tint = a;
                ++epoch;
            }
            return epoch;
        }
        // a new surface frame (a 1) clears the morph draws; every container collects again
        case 9:
            ++containerFrame;
            containerTime = b;
            if (a != 0) {
                morphDraws.clear();
                emptyDraws.clear();
            }
            return 0;
        // whether a morph poses the slot's glass this frame
        case 13: return morphDraws.count(slot) ? 1 : 0;
        // the container's members published for its native state, at image version a
        case 15: {
            const auto& members = containerMembers(slot);
            std::vector<double> input;
            for (const auto& member : members)
                input.insert(input.end(),
                             {static_cast<double>(intern(member.key)),
                              static_cast<double>(member.slot), member.slot < 0 ? -1 : member.id,
                              member.box.x, member.box.y, member.box.width, member.box.height,
                              member.box.radius, member.slot < 0 ? 0 : member.revision,
                              member.slot < 0 ? 0 : member.width,
                              member.slot < 0 ? 0 : member.height});
            paintInputRecord() = std::move(input);
            peach_paint_glass_members_commit(slot, containerFrame, a, members.size());
            return 0;
        }
        case 22: {
            const int material = materialCode(static_cast<uint32_t>(slot));
            return b == -1 ? material : drawsMaterial(material, a, {false, b != 0, c != 0, d});
        }
        case 23: {
            if (morphDraws.count(slot)) return 0;
            const auto& glass = peach_paint::policyStyle(slot, "_liquidGlass");
            return glass.truthy() && takesAnimatedParameters(glass,
                peach_paint::policyStyle(slot, "_liquidGlassRect"),
                peach_paint::policyStyle(slot, "_liquidGlassSdf").truthy());
        }
        default: return 0;
    }
}

}  // namespace peach_glass_author
