#pragma once

#include "css_motion_clock.h"
#include "css_motion_events.h"
#include "css_transform_motion.h"
#include "../peach_core_closure.h"
#include "../peach_core_css.h"
#include "../style/cascade/style_queries.h"
#include "../style/cascade/value_background.h"
#include <algorithm>
#include <map>
#include <unordered_set>

namespace peach_core_impl {

class CssHost;

struct TimelineProgress {
  double value;
  bool atEnd;
  bool operator==(const TimelineProgress&) const = default;
};

class CssAnimations {
public:
  peach::css::Records update(CssHost&, peach::css::Node, double time,
                             const std::shared_ptr<const peach::css::ComputedStyle>&,
                             peach::css::ValueResolver&, const peach::css::StyleQueries&,
                             const peach::css::StyleInputs&, bool& transformChanged, bool vectorShape = false);
  bool advance(CssHost&, double time, std::vector<int>& transformSlots);
  std::span<const peach_style_entry> sampled(int slot) const;
  bool moves(int slot, uint32_t field) const;
  std::span<const peach_style_entry> sampledPaint(int slot, uint32_t field) const;
  std::optional<std::string_view> sampledClip(int slot) const;
  std::optional<TransformRecords> transforms(int slot, size_t group) const;
  bool animatesTransform(int slot) const {
    const auto it = slots_.find(slot);
    return it != slots_.end() && !it->second.transformTracks.empty();
  }
  uint8_t filters(int slot) const;
  bool active() const { return !active_.empty(); }
  bool ending(double time) const;
  // samples the transforms a platform presents, which frames leave unsampled
  void samplePresented(int slot, double time);
  bool hasProgramChanges() const { return !programChanges_.empty(); }
  // starts, turns and drops the transitions of registered custom properties. true when the slot had or has one
  bool transition(peach::css::Node, double time, const peach::css::ComputedStyle* before,
                  const peach::css::ComputedStyle& after, bool hidden, const peach::css::StyleQueries&,
                  peach::css::ValueResolver&, const peach::css::StyleInputs&);
  void motions(int slot, const peach::css::StyleQueries&, std::vector<CssMotion>&) const;
  bool scrollDriven() const { return !scroll_.empty(); }
  void retire(int slot, peach::css::ValueResolver&);
  uint32_t start(CssHost&, peach::css::Slot, std::unique_ptr<peach::css::SheetChunk>,
                 peach::css::StyleAnimation, double time);
  uint32_t command(CssHost&, peach::css::Slot, uint32_t, peach_animation_command,
                   double value, double time, double*, peach::css::ValueResolver&);
  void times(int slot, double time, const peach::css::StyleQueries&, std::vector<double>&) const;
  void collectChanged(std::optional<uint64_t> revision, std::vector<int>&);

private:
  // a registered custom property on its way between two values
  struct PropertyTransition {
    std::string name;
    peach::css::SharedValue from, to, reverseStart;
    double factor = 1;
  };
  struct Program {
    std::unique_ptr<peach::css::SheetChunk> frames;
    std::optional<PropertyTransition> transition;
    peach::css::StyleAnimation animation;
    double start, local = 0, rate = 1;
    uint32_t id;
    bool paused = false, announced = false;
    CssMotionClock clock{start};
    void go(double from, double time);
    double end() const;
    double current(double time) const;
    bool finished(double time) const;
    bool takeFinish(bool finished);
  };
  struct Run {
    peach::css::StyleAnimation animation;
    double start;
    std::optional<double> pause;
    CssMotionClock clock;
    std::optional<TimelineProgress> progress;
    Program* program = nullptr;
    bool settled() const { return program || pause || clock.settled(); }
  };
  template<class T>
  struct Intervals {
    std::vector<T> frames;
    std::vector<double> position, eased;
  };
  struct Track {
    peach_style_entry base;
    uint32_t unit;
    size_t run;
    bool premultiplied;
    std::array<std::vector<double>, 4> channels;
    std::vector<double> coverage;
    std::unique_ptr<Intervals<peach_style_entry>> intervals;
  };
  struct TransformTrack {
    size_t run, group;
    peach::css::Records entries;
    std::vector<std::vector<double>> components;
    std::vector<TransformInterpolation> segments;
    std::vector<double> coverage, position, eased;
  };
  using TransformPresentation = std::array<std::optional<peach::css::Records>, kTransformProperties.size()>;
  struct FilterTrack {
    size_t run, group;
    std::vector<double> position, eased, coverage;
  };
  struct VariableTrack {
    size_t run;
    std::string name;
    peach::css::QuantityKind unit;
    std::vector<double> values, coverage;
    // a color's stops, which `values` then indexes
    std::vector<peach::css::SharedValue> colors;
  };
  struct VariableImage {
    std::shared_ptr<const peach::css::AnimatedImage> source;
    peach::css::Records model, sampled;
  };
  struct VariableImages {
    std::vector<VariableTrack> tracks;
    VariableImage background, mask;
    std::shared_ptr<const peach::css::ComputedPaint> paint;
    const peach::css::StyleQueries* queries;
    peach::css::Node node;
  };
  struct ClipTrack {
    size_t run;
    std::vector<peach::css::ClipPathFrame> frames;
    std::vector<double> position, eased, coverage;
  };
  struct ShadowTrack {
    size_t run;
    Intervals<std::vector<peach::css::ShadowValue>> intervals;
    std::vector<double> coverage;
  };
  struct PositionTrack {
    size_t run, axis;
    bool mask;
    std::vector<peach::css::BackgroundPositionAxis> frames;
    std::vector<double> position, eased, coverage;
  };
  struct MaskPosition {
    std::shared_ptr<const peach::css::ComputedPaint> paint;
    std::array<peach::css::BackgroundPositionAxis, 2> base, current;
    peach::css::Records records;
    bool changed = false;
  };
  struct NodeAnimations {
    uint64_t revision = 0;
    std::vector<Run> runs;
    std::vector<Track> tracks;
    std::vector<TransformTrack> transformTracks;
    TransformPresentation transforms;
    std::vector<FilterTrack> filterTracks;
    std::unique_ptr<VariableImages> variableImages;
    uint8_t filters = 0;
    bool opacityEffect = false;
    std::vector<ClipTrack> clipTracks;
    std::vector<ShadowTrack> shadowTracks;
    std::vector<peach::css::ShadowValue> shadowBase;
    peach::css::Records shadowRecords;
    std::optional<peach::css::LengthPair> dashOffset;
    std::string clipBase, clip;
    bool clipChanged = false;
    std::vector<PositionTrack> positionTracks;
    std::array<peach::css::BackgroundPositionAxis, 2> backgroundBase, background;
    peach::css::Records backgroundRecords;
    std::unique_ptr<MaskPosition> mask;
    bool hasBackgroundPosition = false, backgroundChanged = false;
    peach::css::Records sampled;
    // channels the platform animates on the layer until presentedUntil; a presented opacity
    // keeps the un-animated base opacity as the layer model so Core Animation fill modes
    // reveal the CSS base value without flashing when the animation ends.
    std::vector<peach_motion_property> presented;
    double presentedUntil = 0;
    // the box presented percentages were resolved against
    std::optional<std::array<double, 2>> presentedBox;
    // the style the layer is asked with, held until the start of every run is settled
    std::shared_ptr<const peach::css::ComputedStyle> unsettled;
    bool presentsOpacity() const { return std::ranges::find(presented, PEACH_MOTION_OPACITY) != presented.end(); }
    bool presentsTransform() const { return presented.size() > size_t(presentsOpacity()); }
  };
  struct Finish { peach::css::Slot slot; uint32_t id; };
  static double sampleChannel(const Run&, double time, std::vector<double>& values, bool& settled);
  static bool sampleTransforms(NodeAnimations&, double time, double width = 0, double height = 0);
  static bool sample(NodeAnimations&, double time, peach::css::Slot, const double* box,
                     std::vector<Finish>& finishes, bool frame);
  static void present(CssHost&, int slot, NodeAnimations& next, const NodeAnimations* old,
                      const peach::css::ComputedStyle&);
  std::unordered_map<int, NodeAnimations> slots_;
  std::unordered_set<int> active_, scroll_, presented_;
  std::unordered_map<int, std::map<uint32_t, Program>> programs_;
  uint32_t sequence_ = 0;
  std::unordered_set<int> programChanges_;
};

}  // namespace peach_core_impl
