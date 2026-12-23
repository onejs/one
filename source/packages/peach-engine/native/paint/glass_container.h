#ifndef PEACH_PAINT_GLASS_CONTAINER_H_
#define PEACH_PAINT_GLASS_CONTAINER_H_

#include "glass_content.h"
#include "glass_facts.h"
#include "include/core/SkPicture.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// a glass container whose id-carrying members morph (glass_author.cpp):
// each member's content records apart from its glass, and the container
// replays every recording over its children at the member's pose of the frame
namespace peach_glass_container {

struct Content {
    sk_sp<SkPicture> picture, layers;
    int slot = -1;
    double width = 0, height = 0, revision = 0, paintGeneration = 0;
    // the strings it draws, which a text content transition triggers on
    std::string text;
    // the morph this drawing was recorded under, and the drawing before its
    // commit while that crossfades out
    double transition = NAN;
    std::shared_ptr<const Content> outgoing;
    const void* surface = nullptr;
    bool blends = false, motion = false;
};

// a live member with an id: its subtree revision and its origin in the container
struct Effect {
    int slot;
    uint32_t key;
    double revision;
    double x, y;
};
constexpr int kEffectStride = 5;

// content x, y, width, height, radius, blur and opacity, the glass x, y, width,
// height and radius, then the content transition's start (nan without one),
// progress, whether it folds, and the fold's x and opacity
struct Pose {
    uint32_t key;
    double values[17];
};
constexpr int kPoseStride = 18;

struct Frame {
    std::vector<Effect> effects;
    std::vector<Pose> poses;
    // a morph poses the members, and repaints `extent` in the container's points
    bool posed = false;
    // only removed ids remain, which the container paints out itself
    bool empty = false;
    double extent[4] = {};
    std::unordered_map<uint32_t, Content> contents;
};

inline std::unordered_map<int, Frame> frames;
inline std::unordered_map<int, int> owners;

inline void author(int container, bool posed, bool empty, int effects, int poses,
                   const double* at) {
    Frame& frame = frames[container];
    for (const Effect& effect : frame.effects) {
        const auto owner = owners.find(effect.slot);
        if (owner != owners.end() && owner->second == container) owners.erase(owner);
    }
    frame.effects.clear();
    frame.poses.clear();
    frame.posed = posed;
    frame.empty = empty;
    for (int i = 0; i < effects; ++i, at += kEffectStride) {
        frame.effects.push_back(
                {static_cast<int>(at[0]), static_cast<uint32_t>(at[1]), at[2], at[3], at[4]});
        owners[frame.effects.back().slot] = container;
    }
    for (int i = 0; i < poses; ++i, at += kPoseStride) {
        Pose pose{static_cast<uint32_t>(at[0]), {}};
        std::copy_n(at + 1, 17, pose.values);
        frame.poses.push_back(pose);
    }
    std::copy_n(at, 4, frame.extent);
    for (auto content = frame.contents.begin(); content != frame.contents.end();) {
        const uint32_t key = content->first;
        const bool kept =
                std::any_of(frame.effects.begin(), frame.effects.end(),
                            [key](const Effect& effect) { return effect.key == key; }) ||
                std::any_of(frame.poses.begin(), frame.poses.end(),
                            [key](const Pose& pose) { return pose.key == key; });
        content = kept ? std::next(content) : frame.contents.erase(content);
    }
}

inline void drop(int slot) {
    if (!frames.empty()) frames.erase(slot);
    if (!owners.empty()) owners.erase(slot);
}

inline void disposeSurface(const void* surface) {
    for (auto& [container, frame] : frames)
        std::erase_if(frame.contents,
                      [surface](const auto& entry) { return entry.second.surface == surface; });
}

inline const Content* content(int container, uint32_t key) {
    const auto frame = frames.find(container);
    if (frame == frames.end()) return nullptr;
    const auto found = frame->second.contents.find(key);
    return found == frame->second.contents.end() ? nullptr : &found->second;
}

// the container replaying `slot`'s content this frame, and the member's row.
// both hold until javascript authors the container again, which any callback may
inline const Effect* member(int slot, Frame*& frame) {
    const auto owner = owners.find(slot);
    if (owner == owners.end() || !peach_paint::glassNeedsJsPaint(owner->second)) return nullptr;
    frame = &frames[owner->second];
    for (const Effect& effect : frame->effects)
        if (effect.slot == slot) return &effect;
    return nullptr;
}

inline const Frame* container(int slot) {
    const auto frame = frames.find(slot);
    return frame != frames.end() && peach_paint::glassNeedsJsPaint(slot) ? &frame->second
                                                                          : nullptr;
}

// whether the node's paint follows a replaying container, as that container
// or one of its members, so no record of it holds past the frame
inline bool live(int slot) {
    if (peach_style_store::effectRecord(slot).containerUiKit) return true;
    if (frames.empty()) return false;
    if (container(slot)) return true;
    const auto owner = owners.find(slot);
    return owner != owners.end() && peach_paint::glassNeedsJsPaint(owner->second);
}

// records a member's content for its container, where it has one replaying
// this frame. `draw(layers, motion)` returns the picture of the children that
// ride the glass (`_glassInteractionLayer`) or of the rest, and
// `ink(text, blends)` reads the strings it draws and whether its ink blends
// with the glass beneath, asked again only when the subtree changes
template <typename Draw, typename Ink>
bool record(int slot, double width, double height, const void* surface, double paintGeneration,
            Draw&& draw, Ink&& ink) {
    Frame* frame = nullptr;
    const Effect* row = member(slot, frame);
    if (!row) return false;
    // copies: a draw calls javascript, which may author the container again
    const Effect effect = *row;
    const int owner = owners[slot];
    const auto found = frame->contents.find(effect.key);
    const std::optional<Content> previous =
            found == frame->contents.end() ? std::nullopt : std::optional<Content>(found->second);
    const bool layered = peach_paint::glassVisibleInteraction(slot);
    // decoded image pixels advance the local paint generation without changing the scene packet.
    const bool unchanged = previous && previous->revision == effect.revision &&
                           previous->paintGeneration == paintGeneration &&
                           previous->width == width && previous->height == height &&
                           previous->surface == surface && !layered && !previous->layers &&
                           !peach_paint::glassAnimatedDescendants(slot);
    Content next;
    next.slot = slot;
    next.width = width;
    next.height = height;
    next.revision = effect.revision;
    next.paintGeneration = paintGeneration;
    next.surface = surface;
    if (unchanged) {
        next.picture = previous->picture;
        next.motion = previous->motion;
    } else {
        next.picture = draw(false, next.motion);
    }
    if (layered) {
        bool motion = false;
        next.layers = draw(true, motion);
        next.motion = next.motion || motion;
    }
    if (previous && previous->revision == effect.revision) {
        next.text = previous->text;
        next.blends = previous->blends;
    } else {
        ink(next.text, next.blends);
    }
    const auto current = frames.find(owner);
    if (current == frames.end()) return true;
    bool folds = false;
    for (const Pose& pose : current->second.poses) {
        if (pose.key != effect.key) continue;
        next.transition = pose.values[12];
        folds = pose.values[14] != 0;
        break;
    }
    // folds and replacement nodes can change artwork without changing text
    const bool starts = !std::isnan(next.transition) &&
                        !(previous && previous->transition == next.transition);
    if (previous && starts && (folds || previous->slot != slot || previous->text != next.text)) {
        auto outgoing = std::make_shared<Content>(*previous);
        outgoing->layers = nullptr;
        outgoing->outgoing = nullptr;
        next.outgoing = std::move(outgoing);
    } else if (previous && !starts && !std::isnan(next.transition)) {
        next.outgoing = previous->outgoing;
    }
    current->second.contents[effect.key] = std::move(next);
    return true;
}

// every recording of the container at its pose, over the container at x and y
template <typename Motion>
void draw(SkCanvas* canvas, const Frame& frame, double x, double y, double dpr,
          const Motion& motion) {
    for (const Pose& pose : frame.poses) {
        const auto found = frame.contents.find(pose.key);
        if (found == frame.contents.end()) continue;
        const Content& current = found->second;
        const Content* outgoing = current.outgoing.get();
        double input[23] = {x, y, current.width, current.height,
                            outgoing ? outgoing->width : 0, outgoing ? outgoing->height : 0};
        std::copy_n(pose.values, 12, input + 6);
        std::copy_n(pose.values + 13, 4, input + 18);
        input[22] = dpr;
        peach_glass_content::draw(
                canvas,
                {current.picture.get(), current.width, current.height, current.motion,
                 current.blends},
                current.layers.get(),
                {outgoing ? outgoing->picture.get() : nullptr, input[4], input[5],
                 outgoing && outgoing->motion, outgoing && outgoing->blends},
                input, motion);
    }
}

}  // namespace peach_glass_container

#endif
