#pragma once

#include "../style/cascade/value_properties.h"
#include "../style/cascade/document.h"
#include "css_transform_motion.h"
#include <map>
#include <set>
#include <unordered_set>

namespace peach_core_impl {

class CssHost;

struct VectorPresentation {
  std::optional<peach::css::LengthPair> animation, transition, dashOffset;
  std::optional<double> opacity, strokeWidth, fillOpacity, strokeOpacity;
  std::optional<peach::css::Color> color;
  // what css transitions and animations give, under the `motion` prop's own
  std::optional<double> animatedOpacity;
  std::array<peach::css::Records, kTransformProperties.size()> animatedTransforms;
  peach::css::Records transforms;
  bool empty() const {
    return !animation && !transition && !dashOffset && !opacity && !strokeWidth && !fillOpacity &&
        !strokeOpacity && !color && !animatedOpacity && transforms.empty() &&
        std::ranges::all_of(animatedTransforms, [](const auto& group) { return group.empty(); });
  }
};

class CssVectors {
public:
  void adopt(int slot, uint32_t reference, peach::css::Node, bool shape);
  void place(uint32_t reference, uint32_t parent, uint32_t order);
  void bindChildren(peach::css::StyleDocument&);
  void retire(int slot);
  bool isShape(int slot) const { return shapes_.contains(slot); }
  std::optional<std::pair<double, double>> intrinsicSize(int slot) const;
  void set(int slot, std::span<const uint8_t> bytes);
  void clear(int slot) { clipsDirty_ |= records_.erase(slot) != 0; dirty_.erase(slot); }
  void changed(int root) { if (records_.contains(root)) { dirty_.insert(root); clipsDirty_ = true; } }
  void setClip(int slot, const peach::css::ComputedStyle&);
  bool setMotion(int slot, uint32_t channel, uint32_t unit, std::optional<double> value);
  void setAnimatedDashOffset(int slot, const std::optional<peach::css::LengthPair>&,
                             std::optional<peach::css::LengthPair> VectorPresentation::* = &VectorPresentation::animation);
  void setAnimatedColor(int slot, const std::optional<peach::css::Color>&);
  void setAnimatedOpacity(int slot, std::optional<double>);
  void setAnimatedTransforms(int slot, const std::array<std::optional<TransformRecords>, kTransformProperties.size()>&);
  bool hasPendingChanges() const { return clipsDirty_ || !dirty_.empty() || !dirtyParents_.empty(); }
  void apply(CssHost&, const peach::css::StyleDocument&, bool& layout, bool& transform);

private:
  struct Place {
    uint32_t parent, order;
    bool operator==(const Place&) const = default;
  };
  void invalidatePresentation(int slot, const VectorPresentation&);
  void removeChild(uint32_t reference, const Place&);
  std::unordered_map<int, uint32_t> bySlot_;
  std::unordered_set<int> shapes_;
  std::unordered_map<int, VectorPresentation> presentations_;
  std::unordered_map<uint32_t, peach::css::Node> references_;
  std::unordered_map<uint32_t, Place> places_;
  std::unordered_map<uint32_t, std::set<std::pair<uint32_t, uint32_t>>> children_;
  std::unordered_set<uint32_t> dirtyParents_;
  struct ClipReader {
    std::string fragment, prefix;
    std::optional<std::string> rendered;
  };
  void resolveClips(CssHost&, const peach::css::StyleDocument&, bool& layout, bool& transform);
  std::map<int, std::vector<double>> records_;
  std::unordered_map<int, ClipReader> clips_;
  bool clipsDirty_ = false;
  std::unordered_set<int> dirty_;
};

}  // namespace peach_core_impl
