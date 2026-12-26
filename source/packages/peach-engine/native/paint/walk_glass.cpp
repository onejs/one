#include "walk_internal.h"

using namespace peach_walk;
using namespace peach_scene;

namespace peach_walk {

// containerEdgeEffect across the box: its feather is one render pixel, and its
// rim keeps its point width in the simulated device's own pixels
void paintGlassEdge(SkCanvas* canvas, double dpr, double deviceScale, double x, double y,
                    double w, double h, double cornerRadius, double lightAngle,
                    double intensity, double opacity) {
    const sk_sp<SkRuntimeEffect>& effect = peach_glass::containerEdgeEffect();
    if (!effect) return;
    const double radius = std::min(cornerRadius, std::min(w, h) / 2);
    const double angle = lightAngle * 3.141592653589793 / 180;
    const SkMatrix m = canvas->getTotalMatrix();
    double scaleX = std::hypot(m.getScaleX(), m.getSkewY());
    double scaleY = std::hypot(m.getSkewX(), m.getScaleY());
    if (scaleX == 0) scaleX = dpr;
    if (scaleY == 0) scaleY = dpr;
    // a picture recorder's 1x matrix never widens the feather past one
    // physical pixel of the surface it composites onto
    const double pixelsPerPoint = std::max({dpr, 0.001, std::min(scaleX, scaleY)});
    const double device = deviceScale > 0 ? deviceScale : dpr;
    const float devicePixelsPerPoint = static_cast<float>(pixelsPerPoint * (device / dpr));
    const float uniforms[] = {static_cast<float>(w),
                              static_cast<float>(h),
                              static_cast<float>(radius),
                              static_cast<float>(std::cos(angle)),
                              static_cast<float>(-std::sin(angle)),
                              static_cast<float>(intensity),
                              static_cast<float>(opacity),
                              static_cast<float>(pixelsPerPoint),
                              devicePixelsPerPoint};
    sk_sp<SkShader> shader =
            effect->makeShader(SkData::MakeWithCopy(uniforms, sizeof(uniforms)), nullptr, 0);
    if (!shader) return;
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setShader(std::move(shader));
    canvas->save();
    canvas->translate(static_cast<float>(x), static_cast<float>(y));
    const SkRect bounds = SkRect::MakeWH(static_cast<float>(w), static_cast<float>(h));
#if PEACH_CPU_GLASS_RASTER
    // liquidGlassBorderMask is zero past 3.35 device pixels. leave a raster
    // pixel for clip rounding and skip interpreting the shader over the center.
    if (m.isScaleTranslate()) {
        const float inset = 3.35f / std::max(devicePixelsPerPoint, 0.001f) + 1 / std::min(scaleX, scaleY);
        const SkRect inside = bounds.makeInset(inset, inset);
        if (!inside.isEmpty()) {
            const float r = std::max(0.0, radius - inset);
            canvas->clipRRect(SkRRect::MakeRectXY(inside, r, r), SkClipOp::kDifference, false);
        }
    }
#endif
    canvas->drawRect(bounds, paint);
    canvas->restore();
}

// a hosted portal's glass parent is its destination; an intervening glass
// surface keeps its descendants out of the enclosing container
int nearestGlassContainer(int slot) {
    const auto parent = [](int node) {
        if (kClientPaintWalk && (ints(node)[kFlags] & kPortalView)) {
            const int host = peach_portals::plannedHost(node);
            if (host >= 0) return host;
        }
        return ints(node)[kParent];
    };
    for (int ancestor = parent(slot); ancestor >= 0; ancestor = parent(ancestor)) {
        const auto& record = peach_style_store::effectRecord(ancestor);
        if (record.container) return ancestor;
        if (record.glass) break;
    }
    return -1;
}

double glassContainerSpacing(int slot) {
    const int container = nearestGlassContainer(slot);
    return container >= 0 ? peach_style_store::effectRecord(container).containerSpacing : 0;
}

bool swiftAnimationExiting(int slot) {
#ifdef PEACH_STANDALONE_CORE
    (void)slot;
    return false;
#else
    return peach_swift_animation::exiting(peach_scene_node_handle(slot));
#endif
}

// an exiting view inside a glass container draws no glass of its own; the
// container's morph draws it leaving
bool glassLeavesThroughMorph(int slot) {
    using namespace peach_paint;
    if (!swiftAnimationExiting(slot)) return false;
    for (int at = ints(slot)[kParent]; at >= 0; at = ints(at)[kParent]) {
        const auto* key = styleFacts(at).key(paintField("_glassContainer"));
        if (key && (key->flags & kKeyTruthy)) return true;
    }
    return false;
}

// the damage a draw at the canvas's matrix asks of the next frame, in points
// of the surface; a draw the matrix cannot place asks for `unplaced`
peach_damage::Rect glassDrawDamage(const Walk& walk, SkCanvas* canvas, double x, double y,
                                   double w, double h, const peach_damage::Rect& unplaced) {
    double matrix[9];
    peach_glass::totalMatrix(canvas, matrix);
    Rect projected;
    if (!projectedBounds(matrix, x, y, w, h, projected)) return unplaced;
    return peach_damage::box(jsMax(0, projected.x / walk.dpr), jsMax(0, projected.y / walk.dpr),
                             jsMin(walk.viewRight, (projected.x + projected.w) / walk.dpr),
                             jsMin(walk.viewBottom, (projected.y + projected.h) / walk.dpr));
}

void glassAnimationDamage(const Walk& walk, SkCanvas* canvas, double x, double y, double w,
                          double h) {
    if (!walk.damageId || w <= 0 || h <= 0) return;
    const peach_damage::Rect rect = glassDrawDamage(
            walk, canvas, x, y, w, h, peach_damage::box(0, 0, walk.viewRight, walk.viewBottom));
    if (rect.right > rect.left && rect.bottom > rect.top) {
        auto& damage = damages.at(walk.damageId);
        damage.add(damage.glassAnimation, rect);
    }
}

// the member's children drawn apart from its glass, in its own points: the
// ones that ride the glass (`_glassInteractionLayer`) or the rest. the
// container replays the pictures, so nothing in them culls or blits
bool recordGlassMember(Walk& walk, int slot, double x, double y, double w, double h,
                       double childX, double childY, double txOffX, double txOffY,
                       double pathGen) {
    const bool recorded = peach_glass_container::record(
            slot, w, h, walk.surface, doubles(slot)[kSubGen], [&](bool layers, bool& motion) {
                const InkExtent extent = paintExtent(slot, 0, 0, w, h, false, false);
                const SkRect bounds =
                        !extent.known ? SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f)
                        : extent.left > extent.right
                                ? SkRect::MakeEmpty()
                                : SkRect::MakeLTRB(static_cast<float>(extent.left),
                                                   static_cast<float>(extent.top),
                                                   static_cast<float>(extent.right),
                                                   static_cast<float>(extent.bottom));
                SkPictureRecorder recorder;
                SkRTreeFactory factory;
                Walk recording = walk;
                recording.canvas = recorder.beginRecording(bounds, &factory);
                recording.canvas->translate(static_cast<float>(-x), static_cast<float>(-y));
                recording.flags = (walk.flags | kWalkNoViewportCull | kWalkNoReplay |
                                   kWalkNoGlassReplay | kWalkBakedPass) &
                                  ~kWalkAppMotion;
                recording.retaining = false;
                recording.damage = nullptr;
                recording.scissored = false;
                recording.collect = false;
                recording.retainedStats = nullptr;
                // javascript draws its visits into the recording, and reads
                // the member being recorded from the paint scope
                struct Scope {
                    SkCanvas* mask = maskRecordingCanvas;
                    SkCanvas* outer = maskOuterCanvas;
                    ScrollRaster* scroll = scrollRaster;
                    TableRaster* table = tableRaster;
                    peach_paint::PaintScopeSlot member = peach_paint::paintScopeSlots[3];
                    bool layers = peach_paint::paintScopeLayers;
                    Scope(SkCanvas* canvas, int slot, bool riding) {
                        maskRecordingCanvas = canvas;
                        maskOuterCanvas = nullptr;
                        scrollRaster = nullptr;
                        tableRaster = nullptr;
                        peach_paint::paintScopeSlots[3] = {slot, ints(slot)[kTag]};
                        peach_paint::paintScopeLayers = riding;
                    }
                    ~Scope() {
                        maskRecordingCanvas = mask;
                        maskOuterCanvas = outer;
                        scrollRaster = scroll;
                        tableRaster = table;
                        peach_paint::paintScopeSlots[3] = member;
                        peach_paint::paintScopeLayers = layers;
                    }
                } scope(recording.canvas, slot, layers);
                // motion the recording draws repaints with each replay instead
                peach_damage::Rect kept;
                if (walk.damageId) std::swap(kept, damages.at(walk.damageId).motion);
                const size_t base = order.size();
                orderChildren(slot);
                const size_t end = order.size();
                for (size_t index = base; index < end; ++index) {
                    const int child = order[index];
                    if (paintStyleValue(child, "_glassInteractionLayer").truthy() != layers)
                        continue;
                    double entryX = childX, entryY = childY, generation = pathGen;
                    entryOrigin(slot, child, entryX, entryY, generation);
                    visit(recording, child, entryX, entryY, txOffX, txOffY, nullptr, generation,
                          false);
                }
                order.resize(base);
                if (walk.damageId) {
                    std::swap(kept, damages.at(walk.damageId).motion);
                    motion = kept.has;
                }
                return recorder.finishRecordingAsPicture();
            },
            [&](std::string& text, bool& blends) {
                const double* span = ::glassMorphContentText(slot);
                text.assign(reinterpret_cast<const char*>(static_cast<uintptr_t>(span[0])),
                            static_cast<size_t>(span[1]));
                blends = ::glassMorphContentBlends(slot);
            });
    if (recorded) walk.unrecorded++;
    return recorded;
}

void drawGlassContainerContent(Walk& walk, int slot, double x, double y) {
    const auto* frame = peach_glass_container::container(slot);
    if (!frame) {
        if (const auto imported = importedGlassContent.find(slot);
            imported != importedGlassContent.end() && imported->second.picture) {
            walk.unrecorded++;
            const auto matrix = SkMatrix::Translate(static_cast<float>(x), static_cast<float>(y));
            walk.canvas->drawPicture(imported->second.picture, &matrix, nullptr);
        }
        return;
    }
    walk.unrecorded++;
    peach_glass_container::draw(
            walk.canvas, *frame, x, y, walk.dpr,
            [&](SkCanvas* target, double mx, double my, double mw, double mh) {
                if (!walk.damageId || mw <= 0 || mh <= 0) return;
                peach_damage::unite(damages.at(walk.damageId).motion,
                                    glassDrawDamage(walk, target, mx, my, mw, mh,
                                                    peach_damage::fullRect()));
            });
}

}  // namespace peach_walk

extern "C" void peach_paint_effect_outsets(int slot, int clips) {
    const auto* d = doubles(slot);
    const bool presented = (ints(slot)[peach_scene::kFlags] & peach_scene::kPresentedBox) != 0;
    effectOutsets(slot, d[presented ? peach_scene::kPresentedWidth : peach_scene::kWidth],
                  d[presented ? peach_scene::kPresentedHeight : peach_scene::kHeight],
                  clips != 0, true, paintExtentOutput);
}

extern "C" void peach_paint_glass_author(int slot, int morph, int flags) {
    auto& record = peach_paint::glassContainerFacts[slot];
    record.morph = morph != 0;
    record.emptyDraw = (flags & 1) != 0;
    record.merged = (flags & 2) != 0;
    const double* input = paintStyleInput.data();
    peach_glass_container::author(slot, record.morph, record.emptyDraw,
                                  static_cast<int>(input[0]), static_cast<int>(input[1]),
                                  input + 2);
}

extern "C" void peach_paint_glass_retire(int slot) {
    peach_paint::glassContainerFacts.erase(slot);
    peach_glass_container::drop(slot);
    peach_glass_author::retireContainer(slot);
}

extern "C" void peach_paint_glass_members_commit(
    int slot, double frame, double version, int count) {
    using namespace peach_paint;
    auto& record = glassContainerFacts[slot];
    if (record.frame == frame) return;
    record.frame = frame;
    record.version = version;
    record.state.members.clear();
    const double* at = paintStyleInput.data();
    for (int i = 0; i < count; ++i) {
        GlassMemberFacts member;
        member.key = *at++;
        member.slot = *at++;
        member.tag = *at++;
        for (double& value : member.geometry) value = *at++;
        member.revision = *at++;
        member.width = *at++;
        member.height = *at++;
        if (const auto* content = peach_glass_container::content(slot, member.key)) {
            member.captured = true;
            member.capturedRevision = content->revision;
            member.capturedWidth = content->width;
            member.capturedHeight = content->height;
            member.capturedVersion = version;
            member.layers = content->layers != nullptr;
        }
        record.state.members.push_back(std::move(member));
    }
    updateGlassState(record);
}

extern "C" void peach_transform_translate(int slot, double width, double height);
extern "C" double peach_node_clock(int column, double delta);
extern "C" const double* peach_portal_plan(int query, int slot, double tree, double layout, double result);

void publishGlassPortals(int slot) {
    if (kClientPaintWalk)
        peach_portal_plan(2, slot, peach_node_clock(0, 0), peach_node_clock(3, 0), peach_node_clock(5, 0));
}

double* glassContainerMembers(int container) {
    using namespace peach_scene;
    using namespace peach_paint;
    const auto truthy = [](int slot, const char* field) {
        const auto* key = styleFacts(slot).key(paintField(field));
        return key && (key->flags & kKeyTruthy);
    };
    std::vector<double> members(3, 0);
    for (int at = container; at >= 0; at = ints(at)[kParent]) {
        members[0] += doubles(at)[kX];
        members[1] += doubles(at)[kY];
    }
    const auto visit = [&](auto&& visit, int parent, double offsetX, double offsetY,
                           double translateX, double translateY) -> void {
        for (int child = ints(parent)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
            if (ints(child)[kTextRole] == kTextFragment ||
                (nodeFacts(child).flags & (kNodeHidden | kNodeDetached))) continue;
            if ((ints(child)[kFlags] & kPortalView) && peach_portal_host_of(child) >= 0) continue;
            // an exiting member has left the container; its glass leaves through the morph
            if (policyText(policyStyle(child, "display"), "none") ||
                truthy(child, "_portalSourceHidden") || doubles(child)[kOpacity] == 0 ||
                swiftAnimationExiting(child))
                continue;
            const bool posed = (ints(child)[kFlags] & kPresentedBox) != 0;
            const double x = offsetX + doubles(child)[posed ? kPresentedX : kX];
            const double y = offsetY + doubles(child)[posed ? kPresentedY : kY];
            const double width = doubles(child)[posed ? kPresentedWidth : kWidth];
            const double height = doubles(child)[posed ? kPresentedHeight : kHeight];
            peach_transform_translate(child, width, height);
            const double tx = translateX + peach_style_store::outputBuffer()[0];
            const double ty = translateY + peach_style_store::outputBuffer()[1];
            if (truthy(child, "_liquidGlass")) {
                const auto& config = policyStyle(child, "_liquidGlass");
                const auto& corners = config.get("cornerRadii");
                const auto& corner = config.get("cornerRadius");
                double radius = corner.kind == kNumber || corner.kind == kBoundScalar ? corner.numericValue() : 16;
                if (std::isnan(radius)) radius = 16;
                if (corners.kind == kArray) {
                    radius = -INFINITY;
                    for (const auto& item : corners.elements)
                        radius = peach_js::max(radius, item.numericValue());
                }
                radius = peach_js::min(radius, peach_js::min(width, height) / 2);
                members.insert(members.end(), {static_cast<double>(child), x, y, width, height,
                                               radius, tx, ty});
                ++members[2];
            } else if (!truthy(child, "_glassContainer")) {
                visit(visit, child, x, y, tx, ty);
                if (nodeFacts(child).kind == paintField("portal-host"))
                    if (const auto* portals = hostedPortalViews(child))
                        for (int portal : *portals) visit(visit, portal, x, y, tx, ty);
            }
        }
    };
    visit(visit, container, 0, 0, 0, 0);
    paintDamageOutput = std::move(members);
    return paintDamageOutput.data();
}


bool glassMorphContentBlends(int slot) {
    using namespace peach_scene;
    using namespace peach_paint;
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
        if (ints(child)[kTextRole] == kTextFragment || !nodeFacts(child).clientInputs) continue;
        if (policyStyle(child, "_glassInteractionLayer").truthy()) continue;
        if (policyStyle(child, "_plusVibrancy").truthy() ||
            policyStyle(child, "_backdropColorMatrix").truthy() ||
            policyStyle(child, "_legacyVibrancy").truthy()) return true;
        if (peach_style_store::visualBlendMode(child) != 0 ||
            glassMorphContentBlends(child)) return true;
    }
    return false;
}

double* glassMorphContentText(int slot) {
    using namespace peach_scene;
    using namespace peach_paint;
    static std::string text;
    text.clear();
#ifndef PEACH_CORE_ABI
    const auto visit = [&](auto&& visit, int parent) -> void {
        for (int child = ints(parent)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
            if (ints(child)[kTextRole] == kTextFragment || !nodeFacts(child).clientInputs) continue;
            if (nodeFacts(child).kind == paintField("text")) {
                text.append(peach_core_scene::collectedSceneText(child));
                text.push_back('\x1f');
            } else visit(visit, child);
        }
    };
    if (kClientPaintWalk) visit(visit, slot);
#endif
    paintDamageOutput = {static_cast<double>(reinterpret_cast<uintptr_t>(text.data())),
                         static_cast<double>(text.size())};
    return paintDamageOutput.data();
}

namespace peach_walk {
struct GlassPublication {
    double flattening = 0;
    bool tenant = false, replayed = false;
};
std::unordered_map<int, GlassPublication> glassPublications;
size_t flattenedGlassCount = 0;

void forgetGlassPublication(int slot) {
    if (glassPublications.empty()) return;
    const auto found = glassPublications.find(slot);
    if (found == glassPublications.end()) return;
    flattenedGlassCount -= found->second.flattening > 0;
    glassPublications.erase(found);
}

bool glassPublicationInRoot(int slot, int root) {
    while (slot >= 0 && slot != root) slot = ints(slot)[kParent];
    return slot == root;
}
}

int peach_paint::setGlassAppearance(double tint, bool reduceTransparency, bool increaseContrast) {
    auto& policy = policyContext;
    const bool tintChanged = policy.glassTintAmount != tint;
    const bool transparencyChanged = policy.reduceTransparency != reduceTransparency;
    const bool contrastChanged = policy.increaseContrast != increaseContrast;
    if (!tintChanged && !transparencyChanged && !contrastChanged) return 0;
    const bool crossedNeutral = (policy.glassTintAmount == 0.5) != (tint == 0.5);
    policy.glassTintAmount = tint;
    policy.reduceTransparency = reduceTransparency;
    policy.increaseContrast = increaseContrast;
    int bits = 0;
    if (tintChanged) bits |= kGlassAppearanceTint;
    if (crossedNeutral || transparencyChanged) bits |= kGlassAppearanceMaterial;
    if (contrastChanged) bits |= kGlassAppearanceContrast;
    // glass programs bake the material and its shader uniforms at authoring time.
    for (const auto& [slot, publication] : glassPublications) {
        if (!publication.replayed || policyStyle(slot, "_liquidGlass").kind == kObject)
            glassPrograms.drop(slot);
    }
    return bits;
}

void peach_paint::glassSlotsInRoot(int rootSlot, std::vector<int>& out) {
    out.clear();
    if (rootSlot < 0) return;
    for (const auto& [glass, publication] : glassPublications)
        if (glassPublicationInRoot(glass, rootSlot)) out.push_back(glass);
}

void peach_paint::tenantGlassSlotsInRoot(int rootSlot, std::vector<int>& out) {
    out.clear();
    for (const auto& [glass, publication] : glassPublications)
        if (publication.tenant && glassPublicationInRoot(glass, rootSlot)) out.push_back(glass);
}

void peach_paint::glassDamageOutsets(int slot, double w, double h, double out[4]) {
    effectOutsets(slot, w, h, (ints(slot)[kPaintBits] & kPaintClip) != 0, true, out);
}

extern "C" void peach_glass_publish(int slot, double flattening, bool tenant) {
    auto& before = glassPublications[slot];
    flattenedGlassCount -= before.flattening > 0;
    before = {flattening, tenant};
    flattenedGlassCount += flattening > 0;
    if (flattening > 0) glassPrograms.applyCover(slot, flattening);
    if (flattening > 0 && flattening < 1) peach_paint_glass_draw(slot, 2);
}

int glassFrameLifecycle(int mode, SkSurface* surface, double id, double dpr, double value);
#ifndef PEACH_GUEST
double peach_tenant_snapshot(double* scale);
#endif
namespace peach_scene_client { void yieldFrame(); }

extern "C" EMSCRIPTEN_KEEPALIVE double peach_paint_glass_query(
        int operation, int slot, double a, double b, double c, double d) {
    switch (operation) {
        case 0: return peach_paint::glassAnimatedDescendants(slot);
        case 1: return peach_paint::glassVisibleInteraction(slot);
        case 2: return peach_paint::coveredGlassFlattening(slot, a);
        case 3: return peach_paint::hasGlassCover(slot);
        case 4: return peach_paint::glassCoverProgress(a, b, c, d);
        case 5: {
            if (slot == -2) return d;
            const int material = slot == 5 ? 4 : slot;
            const bool nan = ((material == 0 || material == 8) && (std::isnan(a) || std::isnan(b))) ||
                             (material == 4 && std::isnan(c));
            const double extent = nan ? NAN : peach_glass::materialExtent(material, c, a, b);
            return peach_js::max(d, extent);
        }
        case 6: {
            if (slot < 0 || paintStyleInput.size() != 5 + static_cast<size_t>(slot) * 4) return 0;
            double* values = paintStyleInput.data();
            const auto bounds = peach_paint::glassRectExtent(values, values + 5, slot, values[4]);
            values[0] = bounds.left; values[1] = bounds.top;
            values[2] = bounds.right - bounds.left; values[3] = bounds.bottom - bounds.top;
            return 1;
        }
        case 7: return reinterpret_cast<uintptr_t>(glassContainerMembers(slot));
        case 17: return reinterpret_cast<uintptr_t>(a != 0
            ? glassPrograms.retainedUIKit(slot, ints(slot)[kTag], reinterpret_cast<double*>(static_cast<uintptr_t>(a)))
            : glassPrograms.uikit(slot, ints(slot)[kTag]));
        case 18: {
            publishGlassPortals(slot);
            std::vector<int> retired;
            bool dirty = false;
            for (auto& [container, facts] : peach_paint::glassContainerFacts) {
                if (!peach_paint::policyStyle(container, "_glassContainer").truthy()) {
                    retired.push_back(container);
                    continue;
                }
                int owner = container;
                while (owner >= 0 && owner != slot) owner = peach_paint_mount_parent(owner);
                if (slot >= 0 && owner != slot) continue;
                peach_glass_author::query(15, container, a, 0, 0, 0);
                for (const int changed : peach_paint::syncGlassState(container))
                    dirty |= peach_scene_dirty(changed, 1, 0) != 0;
            }
            for (const int container : retired) peach_paint_glass_retire(container);
            return dirty;
        }
        case 19: {
            publishGlassPortals(slot);
            peach_paint::AppPortalOrder portals;
            const auto& covers = peach_paint::rootGlassCoversFor(slot, &portals);
            if (!flattenedGlassCount && covers.empty()) return 0;
            bool dirty = false;
            for (auto& [glass, publication] : glassPublications) {
                if (!glassPublicationInRoot(glass, slot)) continue;
                const double progress = peach_paint::coveredGlassFlatteningWithCovers(
                    glass, slot, a, covers, portals.slotToRow);
                if (progress == publication.flattening) continue;
                if (publication.replayed) {
                    glassPrograms.applyCover(glass, progress);
                    flattenedGlassCount -= publication.flattening > 0;
                    publication.flattening = progress;
                    flattenedGlassCount += progress > 0;
                }
                dirty |= peach_scene_dirty(glass, 1, 0) != 0;
                peach_paint_glass_draw(glass, 2);
            }
            return dirty;
        }
        case 10: {
            const double* input = paintClientInput.data();
            return peach_glass_author::drawValue(slot, peach_paint::readPaintValue(input), a, b, c, d);
        }
        case 27: {
#ifndef PEACH_CORE_ABI
            if (!kClientPaintWalk) return 0;
            if (peach_paint_glass_query(19, slot, a, 0, 0, 0))
                peach_scene_client::yieldFrame();
#endif
            return 0;
        }
        case 25: {
            const auto& policy = peach_paint::policyContext;
            const int flags = int(policy.dark) | (int(policy.reduceTransparency) << 1) |
                              (int(policy.increaseContrast) << 2);
            return peach_glass_author::query(8, flags, policy.glassTintAmount, 0, 0, 0);
        }
        case 24:
            return glassFrameLifecycle(slot, reinterpret_cast<SkSurface*>(static_cast<uintptr_t>(a)),
                                       b, c, d);
#ifndef PEACH_GUEST
        case 20:
            for (const auto& [glass, publication] : glassPublications)
                if (glassPublicationInRoot(glass, slot)) return 1;
            return 0;
#endif
        default: return peach_glass_author::query(operation, slot, a, b, c, d);
    }
}

#ifndef PEACH_CORE_ABI
void peach_paint_sync_root_glass(int slot, bool refresh, double now, double imageVersion) {
    if (refresh) peach_paint_glass_query(9, -1, 0, now, 0, 0);
    if (peach_paint_glass_query(18, slot, imageVersion, 0, 0, 0))
        peach_scene_client::yieldFrame();
}
#endif

extern "C" void peach_paint_capture_set(int slot, int live) {

    peach_paint::ensurePaintCapacity(static_cast<size_t>(slot) + 1);
    auto& flags = peach_paint::paintNodeFacts[slot].flags;
    if (live) flags |= peach_paint::kNodeLiveCapture;
    else flags &= ~peach_paint::kNodeLiveCapture;
}

void peach_paint_glass_inputs_publish(int slot) {
    peach_glass_author::query(15, slot, peach_paint::classificationContext.ckVersion, 0, 0, 0);
}
peach_paint::PaintValue paintGlassValues(int slot, int flags) {
    using namespace peach_paint;
    const bool frameInputs = flags & peach_glass_author::kFrameInputs;
    if (frameInputs) publishGlassPortals(slot);
    PaintValue value;
#ifndef PEACH_GUEST
    const int fields = flags & peach_glass_author::kStyleInputs;
    if (kClientPaintWalk && fields) {
        value = samplePaintGlassInput(slot, fields);
    }
#endif
    if (!frameInputs) return value;
    const auto frame = peach_glass_author::frameInput;
    value.kind = kObject;
    const auto number = [](double input) {
        PaintValue scalar;
        scalar.kind = kNumber;
        scalar.number = input;
        return scalar;
    };
    const auto setNumber = [&](const char* name, double input) {
        value.members.emplace(paintField(name), number(input));
    };
    const auto setArray = [&](const char* name, std::initializer_list<double> inputs) {
        auto& field = value.members[paintField(name)];
        field.kind = kArray;
        field.elements.reserve(inputs.size());
        for (const double input : inputs) field.elements.push_back(number(input));
    };
    setNumber("now", frame.epoch);
    setNumber("border", slot);
    setArray("traits", {double(policyGlassDark(slot)), double(policyContext.reduceTransparency),
                        double(policyContext.increaseContrast), policyContext.glassTintAmount});
#ifndef PEACH_GUEST
    const auto& glass = flags & 1 ? value.get("_liquidGlass") : policyStyle(slot, "_liquidGlass");
    if (glass.get("backdropSource").text == "tenant") {
        double tenantScale = 0;
        const double image = peach_tenant_snapshot(&tenantScale);
        if (image) setArray("tenant", {image, tenantScale / frame.dpr, frame.surface});
    }
#endif
    if (frame.realize)
        setArray("prewarm", {frame.canvas, frame.surface, frame.surface, frame.dpr, frame.epoch});
    return value;
}
extern "C" uintptr_t peach_scene_bounds_out();
extern "C" void peach_scene_bounds(int slot, int hasExtent, double l, double t, double r, double b);
extern "C" void peach_damage_add(int id, int bucket, double left, double top, double right, double bottom);
extern "C" void peach_paint_glass_draw(int slot, int part) {
    const int id = peach_glass_author::frameInput.damage;
    if (!id) return;
    const auto* geometry = doubles(slot);
    const bool presented = (ints(slot)[kFlags] & kPresentedBox) != 0;
    const auto extent = paintExtent(slot, 0, 0,
                                    geometry[presented ? kPresentedWidth : kWidth],
                                    geometry[presented ? kPresentedHeight : kHeight], true, false);
    if (extent.known && extent.left > extent.right) return;
    if (extent.known) {
        peach_scene_bounds(slot, 1, extent.left, extent.top, extent.right, extent.bottom);
        const auto* result = reinterpret_cast<const double*>(peach_scene_bounds_out());
        if (result[0] == 0) return;
        if (result[0] == 1) {
            peach_damage_add(id, 2, result[1], result[2], result[3], result[4]);
            return;
        }
    }
    peach_damage_add(id, 2, -INFINITY, -INFINITY, INFINITY, INFINITY);
}

extern "C" peach_damage::Damage peach_scene_glass_damage(int root) {
    peach_damage::Damage damage = peach_damage::kNoDamage;
    glassPrograms.rectangles([&](int slot, double tag) {
        if (ints(slot)[kTag] != tag) return;
        bool inside = false;
        for (int current = slot; current >= 0; current = ints(current)[kParent]) {
            if (current == root) { inside = true; break; }
            if (ints(current)[kFlags] & kPortalView) break;
        }
        if (!inside) return;
        double extent[4];
        if (glassPrograms.rectangleVisualExtent(slot, tag, extent))
            damage = peach_damage::join(damage, peach_scene::visualDamage(
                slot, extent[0], extent[1], extent[2], extent[3]));
    });
    return damage;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_glass_frame(double surface, int width, int height,
                                                       double epoch) {
    glasses.frame(surface, width, height, epoch);
}

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_glass_program_input() {
    return glassPrograms.input();
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_glass_program_begin(
        int slot, double id, double tag, double w, double h, double x, double y, int fixed, int rect) {
    glassPrograms.begin(slot, id, tag, w, h, x, y, fixed != 0, rect != 0);
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_glass_program_op(
        int kind, double x, double y, double w, double h) {
    glassPrograms.op(kind, x, y, w, h);
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_glass_program_end() { glassPrograms.end(); }
std::vector<double> peach_glass_program_pack(int slot) {
    using namespace peach_scene;
    const bool presented = (peach_paint::policyInteger(slot, kFlags) & kPresentedBox) != 0;
    const double width = peach_paint::policyNumber(slot, presented ? kPresentedWidth : kWidth);
    const double height = peach_paint::policyNumber(slot, presented ? kPresentedHeight : kHeight);
    if (!peach_core_scene::controllerGlass(slot).empty() &&
        !glassPrograms.hasProgram(slot, peach_paint::policyInteger(slot, kTag), width, height)) {
        peach_glass_author::FrameInputScope scope;
        peach_glass_author::frameInput.dpr = peach_core_scene::sceneDevice().scale;
        peach_glass_author::frameInput.realize = 0;
        peach_glass_author::frameInput.damage = 0;
        peach_glass_author::author(slot);
    }
    return glassPrograms.packet(slot);
}
bool peach_glass_program_receive(const uint8_t* bytes, size_t length, int slot) {
    const double localTag = slot >= 0 ? ints(slot)[kTag] : -1;
    if (!glassPrograms.receive(bytes, length, slot, localTag)) return false;
    if (slot >= 0) {
        forgetGlassPublication(slot);
        if (glassPrograms.hasRegularGlass(slot, ints(slot)[kTag])) {
            if (peach_paint::policyStyle(slot, "_liquidGlass").kind == peach_paint::kObject &&
                !peach_glass_author::materialDraws(slot))
                glassPrograms.drop(slot);
            else
                glassPublications[slot].replayed = true;
        }
    }
    return true;
}
void peach_glass_program_forget(int slot) {
    glassPrograms.drop(slot);
    forgetGlassPublication(slot);
}
bool peach_glass_program_has_adaptive_ink(int slot, double tag) {
    return glassPrograms.hasAdaptiveInk(slot, tag);
}
bool peach_glass_any_recorded() {
    return peach_core_scene::hasAnyControllerGlass() || !glassPrograms.empty();
}
bool peach_backdrop_group_any() { return !backdropGroupInputs.empty(); }
bool peach_glass_content_any() { return !peach_glass_container::frames.empty(); }
bool peach_scroll_paint_any() { return !scrollIndicators.empty() || !fadingEdges.empty(); }
bool peach_glass_recorded(int slot) {
    if (!peach_glass_any_recorded()) return false;
    return !peach_core_scene::controllerGlass(slot).empty() ||
        (peach_core_scene::sceneReplayed(slot) &&
         glassPrograms.hasProgram(slot, peach_paint::policyInteger(slot, peach_scene::kTag)));
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_glass_program_frame(
        SkSurface* surface, double id, double dpr, double now) {
    frameWalkedRoots.clear();
    frameMaterialImages.clear();
    frameVariableBlurImages.clear();
    glassPrograms.frame(surface, id, dpr, now);
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_glass_program_capture_push(
        SkCanvas* source, SkCanvas* target, int preservesOutput) {
    glassPrograms.pushCaptureSpace(source, target, preservesOutput != 0);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_glass_program_capture_pop() {
    glassPrograms.popCaptureSpace();
}
static_assert(peach_glass::GlassPrograms::kCapacity == peach_glass_resolve::kInputLength,
              "the resolution clears the whole input block");
class GlassProgramSink final : public peach_glass_resolve::Sink {
 public:
    double* input() override { return glassPrograms.input(); }
    void op(int kind, double x, double y, double w, double h) override {
        glassPrograms.op(kind, x, y, w, h);
    }
    void tenant(double surface, double image, double scale) override {
        glassPrograms.tenant(surface, peach::lanePointer<SkImage>(image), scale);
    }
};
double glassConfigRecord[peach_glass_resolve::kRecordLength];
// the record's config drawn at x, y, w, h into the open glass program. flags:
// dark 1, draws its uikit material 2, reduce transparency 4, increase contrast
// 8, a numbered backdrop key 16, any backdrop key 32, layered 64
extern "C" EMSCRIPTEN_KEEPALIVE int peach_glass_config_resolve(double x, double y, double w, double h,
                                                        int flags, double tintAmount,
                                                        double surface, double tenantImage,
                                                        double tenantScale, double motionSlot,
                                                        double backdropKey) {
    const auto handle = [](const sk_sp<SkRuntimeEffect>& effect) {
        return static_cast<double>(reinterpret_cast<uintptr_t>(effect.get()));
    };
    peach_glass_resolve::Environment env;
    env.softEffect = handle(peach_soft_glass::effect());
    env.lensEffect = handle(peach_glass::refractionLensEffect());
    env.endsEffect = handle(peach_glass::refractionEndsEffect());
    env.adaptiveEffect = handle(peach_glass::adaptiveForegroundEffect());
    env.x = x; env.y = y; env.w = w; env.h = h;
    env.dark = flags & 1;
    env.drawsMaterial = flags & 2;
    env.reduceTransparency = flags & 4;
    env.increaseContrast = flags & 8;
    env.backdropNumbered = flags & 16;
    env.backdropKeyed = flags & 32;
    env.layered = flags & 64;
    env.tintAmount = tintAmount;
    env.surface = surface;
    env.tenantImage = tenantImage;
    env.tenantScale = tenantScale;
    env.motionSlot = motionSlot;
    env.backdropKey = backdropKey;
    GlassProgramSink sink;
    return peach_glass_resolve::resolve(glassConfigRecord, env, sink);
}
#ifndef PEACH_STANDALONE_PAINT
namespace {
void drawOverlayGlass(SkCanvas* canvas, SkSurface* surface, double surfaceId, double dpr, double now,
                      const double* config, peach_glass_resolve::Environment& env) {
    using namespace peach_glass_resolve;
    env.softEffect = peach::pointerLane(peach_soft_glass::effect().get());
    env.lensEffect = peach::pointerLane(peach_glass::refractionLensEffect().get());
    env.endsEffect = peach::pointerLane(peach_glass::refractionEndsEffect().get());
    env.adaptiveEffect = peach::pointerLane(peach_glass::adaptiveForegroundEffect().get());
    env.backdropKeyed = true;
    env.backdropKey = env.drawsMaterial ? 0 : -9007199254740991.0;
    GlassProgramSink sink;
    glassPrograms.begin(-1, 0, 0, env.w, env.h, 0, 0, false, false);
    const int result = resolve(config, env, sink);
    glassPrograms.end();
    if (result == kMissingEffects) peach_fatal("native liquid glass effects were not initialized");
    glassPrograms.frame(surface, surfaceId, dpr, now);
    peach_glass::Key key;
    key.slot = -1; key.tag = 0; key.w = env.w; key.h = env.h;
    key.opacity = 1; key.dpr = dpr;
    peach_glass::totalMatrix(canvas, key.matrix);
    glassPrograms.draw(canvas, -1, key);
}
}
void peach_glass_resolve::drawToolbarOverlay(
        SkCanvas* canvas, SkSurface* surface, double surfaceId, double dpr, double now,
        double x, double y, double w, double h, double radius,
        bool dark, bool reduceTransparency, bool increaseContrast, double tintAmount,
        SkImage* tenant, double tenantScale) {
    static double config[kRecordLength];
    static double configuredRadius = -1;
    if (configuredRadius != radius) {
        writeToolbarButton(radius, config);
        configuredRadius = radius;
    }
    Environment env;
    env.x = x; env.y = y; env.w = w; env.h = h;
    env.dark = dark;
    env.drawsMaterial = !reduceTransparency && !increaseContrast && tintAmount == 0.5;
    env.reduceTransparency = reduceTransparency;
    env.increaseContrast = increaseContrast;
    env.tintAmount = tintAmount;
    env.tenantImage = peach::pointerLane(tenant);
    env.tenantScale = tenant ? tenantScale / dpr : 1;
    env.surface = tenant ? surfaceId : 0;
    drawOverlayGlass(canvas, surface, surfaceId, dpr, now, config, env);
}
void peach_glass_resolve::drawMagnifierLens(SkCanvas* canvas, SkSurface* surface, double dpr,
                                            double now, double w, double h, double radius,
                                            double bend) {
    double config[kRecordLength];
    const double side = std::min(w, h);
    writePreset(1, radius, 1, 0, config);
    const auto set = [&](Field field, std::initializer_list<double> values) {
        std::copy(values.begin(), values.end(), config + fieldOffset(field));
    };
    set(Field::ColorScheme, {1});
    set(Field::InteractionIntensity, {bend});
    set(Field::Thickness, {0.85});
    set(Field::LightIntensity, {0});
    set(Field::AmbientStrength, {0});
    set(Field::EdgeAmbient, {0});
    set(Field::LensStrength, {0});
    set(Field::Magnification, {1});
    set(Field::RefractionInset, {2});
    set(Field::RefractionZone, {8});
    set(Field::RefractionSharpShare, {0});
    set(Field::RefractionExponent, {2.4});
    set(Field::RefractionAnisotropy, {1, 1});
    set(Field::RefractionSampleOffset, {0, 0});
    set(Field::FoldLimit, {41, 0.18});
    set(Field::RimFold, {0, 0.25 * side, 0.117 * side});
    set(Field::RimWidth, {2 / dpr});
    set(Field::Vibrancy, {1});
    set(Field::VibrancyDark, {NAN});
    set(Field::ChromaticAberration, {side / 95 * bend});
    set(Field::TintColor, {1, 1, 1, 0});
    set(Field::DarkTintColor, {0, 0, 0, 0});
    set(Field::BlurSigma, {0});
    set(Field::ContinuousCorners, {1});
    set(Field::RefractVariant, {2});
    set(Field::LensOptics, {1, 1, 0.68, 0, 0, 1, 0});
    set(Field::Contour, {0});
    for (const Field rim : {Field::RimLight, Field::RimDark}) {
        std::fill_n(config + fieldOffset(rim), 16, NAN);
        set(rim, {0, 0, 0});
    }
    std::fill_n(config + fieldOffset(Field::Shadow), 9, NAN);
    Environment env;
    env.x = env.y = 0; env.w = w; env.h = h;
    env.tintAmount = 0.5;
    drawOverlayGlass(canvas, surface, peach::pointerLane(surface), dpr, now, config, env);
}
#endif
extern "C" EMSCRIPTEN_KEEPALIVE int peach_glass_program_draw(
        SkCanvas* canvas, int slot, double tag, double x, double y, double w, double h,
        int portal, int layered) {
    peach_glass::Key key;
    key.slot = slot;
    key.tag = tag; key.x = x; key.y = y; key.w = w; key.h = h;
    key.portal = portal; key.layered = layered;
    key.opacity = slot >= 0 ? doubles(slot)[kOpacity] : 1;
    key.dpr = glassPrograms.dpr();
    peach_glass::totalMatrix(canvas, key.matrix);
    const bool drawn = glassPrograms.draw(canvas, slot, key);
    return (drawn ? 2 : 0) | (glassPrograms.moving() ? 1 : 0);
}

// a group whose last member left releases its recordings
extern "C" void peach_backdrop_group_release(uint32_t name) {
    const std::string& group = peach_paint::paintStrings.at(name);
    for (auto& [surface, captures] : backdropGroups)
        if (captures.erase(group) > 0) ++backdropGroupVersion;
}


// the surface's crops a frame invalidates: by the ingress its accumulator's
// begin took (source, portal, then each glass's content), or every crop for a
// frame painted without one (`damageId` 0). the count invalidated
extern "C" EMSCRIPTEN_KEEPALIVE int peach_glass_cache_frame(double surface, double dpr,
                                                            int damageId) {
    if (!damageId) return glassBackdropCache.frame(surface, dpr, nullptr, nullptr);
    const peach_damage::Accumulator& a = damages.at(damageId);
    const peach_damage::Damage source{a.cacheSource.left, a.cacheSource.top,
                                      a.cacheSource.right, a.cacheSource.bottom, false, false};
    const peach_damage::Damage portal{a.cachePortal.left, a.cachePortal.top,
                                      a.cachePortal.right, a.cachePortal.bottom, false, false};
    int invalidated = glassBackdropCache.frame(
            surface, dpr, a.cacheSource.has ? &source : nullptr,
            a.cachePortal.has ? &portal : nullptr,
            a.cacheSourceHasBoxes ? &a.cacheSourceBoxes : nullptr,
            a.cachePortalHasBoxes ? &a.cachePortalBoxes : nullptr);
    for (const peach_damage::GlassContent& glass : a.cacheGlassContents) {
        invalidated += glassBackdropCache.contentDamage(
                surface, glass.id, glass.level != 0,
                {glass.rect.left, glass.rect.top, glass.rect.right, glass.rect.bottom, false, false},
                dpr);
    }
    return invalidated;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_glass_cache_dispose(double surface) {
    glassPrograms.dispose(surface);
    glassBackdropCache.dispose(surface);
    uint64_t surfaceBits;
    std::memcpy(&surfaceBits, &surface, sizeof surfaceBits);
    std::string prefix;
    peach_glass::appendU64(prefix, surfaceBits);
    prefix.push_back(':');
    eraseBackdropStreaksForPrefix(prefix);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_glass_blur_dispose(double parent) {
    if (!parent) {
        peach_uikit_glass::SdfDisplacementDraw::clearCache();
        return;
    }
    SkSurface* surface = peach::lanePointer<SkSurface>(parent);
    glassPrograms.disposeSurface(surface);
    peach_glass_container::disposeSurface(surface);
    glassMaterial.dispose(reinterpret_cast<uintptr_t>(surface));
    variableBlur.dispose(surface);
    peach_uikit_glass::SdfDisplacementDraw::disposeCache(surface);
}

std::vector<uint8_t> peach_glass_content_pack(int slot) {
    if (peach_glass_container::frames.empty()) return {};
    peach_scene_glass_content_record paint{};
    peach_glass_container::Frame* owner = nullptr;
    std::vector<uint8_t> picture;
    if (const auto* member = peach_glass_container::member(slot, owner)) {
        paint.mode = 1;
        if (owner->posed) {
            std::copy_n(owner->extent, 4, paint.extent);
            paint.extent[0] -= member->x;
            paint.extent[1] -= member->y;
        }
    } else if (const auto* container = peach_glass_container::container(slot)) {
        paint.mode = container->empty ? 3 : 2;
        std::copy_n(container->extent, 4, paint.extent);
        SkPictureRecorder recorder;
        auto* canvas = recorder.beginRecording(SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f));
        peach_glass_container::draw(canvas, *container, 0, 0, glassPrograms.dpr(),
                                  [](SkCanvas*, double, double, double, double) {});
        picture = peach_text_transport::picture(recorder.finishRecordingAsPicture());
        paint.bytes = picture.size();
    } else return {};
    std::vector<uint8_t> packet(sizeof paint + picture.size());
    std::memcpy(packet.data(), &paint, sizeof paint);
    if (!picture.empty()) std::memcpy(packet.data() + sizeof paint, picture.data(), picture.size());
    return packet;
}

bool peach_glass_imported_content_any() { return !importedGlassContent.empty(); }

void peach_glass_content_adopt(int slot, const uint8_t* bytes, size_t length) {
    if (!length) {
        if (!importedGlassContent.empty()) importedGlassContent.erase(slot);
        return;
    }
    auto& content = importedGlassContent[slot];
    std::memcpy(&content.paint, bytes, sizeof content.paint);
    content.picture = peach_text_transport::picture(bytes + sizeof content.paint, content.paint.bytes,
                                                      peach_text_transport::pictureScope(slot), slot);
}

std::vector<double> peach_backdrop_group_pack(int slot) {
    if (backdropGroupInputs.empty()) return {};
    const auto inputs = backdropGroupInputs.find(slot);
    return inputs == backdropGroupInputs.end() || inputs->second[0] == 0 ? std::vector<double>{} :
        std::vector<double>{inputs->second.begin(), inputs->second.end()};
}

void peach_backdrop_group_adopt(int slot, const uint8_t* bytes, size_t length) {
    if (length) std::memcpy(backdropGroupInputs[slot].data(), bytes, length);
    else if (!backdropGroupInputs.empty()) backdropGroupInputs.erase(slot);
}

peach_scene_scroll_paint_record peach_scroll_paint_pack(int slot) {
    peach_scene_scroll_paint_record paint{};
    if (slot < static_cast<int>(scrollIndicators.size())) {
        const auto& s = scrollIndicators[slot];
        if (s.drawnAlpha > 0) {
            paint.pos = s.drawnPos;
            paint.length = s.drawnLength;
            paint.alpha = s.drawnAlpha;
            paint.thickness = s.thickness;
            paint.margin = s.margin;
            paint.radius = s.radius;
            if (s.horizontal) paint.flags |= PEACH_SCROLL_INDICATOR_HORIZONTAL;
            if (s.white) paint.flags |= PEACH_SCROLL_INDICATOR_WHITE;
            if (s.rtl) paint.flags |= PEACH_SCROLL_INDICATOR_RTL;
        }
    }
    if (slot < static_cast<int>(fadingEdges.size())) {
        const auto& edge = fadingEdges[slot];
        if (edge.edges) {
            paint.fadingLength = edge.length;
            paint.fadingEdges = edge.edges;
            if (edge.horizontal) paint.flags |= PEACH_SCROLL_FADING_HORIZONTAL;
        }
    }
    return paint;
}


namespace peach_glass_author {
double frameTime = 0;
}

int glassFrameLifecycle(int mode, SkSurface* surface, double id, double dpr, double value) {
    using peach_glass_author::frameTime;
    if (mode == 0) {
        frameTime = value;
        return 0;
    }
    if (mode == 2) {
        glassPrograms.frame(nullptr, 0, 1, frameTime);
        glasses.frame(0, 0, 0, glasses.epoch());
        if (surface) {
            peach_glass_cache_dispose(id);
            peach_glass_blur_dispose(reinterpret_cast<uintptr_t>(surface));
        }
        return 0;
    }
    return 0;
}
