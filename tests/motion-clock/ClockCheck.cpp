#include "../../source/packages/peach-engine/native/core/css/css_animation.h"
#include "../../source/packages/peach-engine/native/core/css/css_host.h"
#include "../../source/packages/peach-engine/native/core/css/css_transition.h"
#include "../../source/packages/peach-engine/native/core/host_now.h"
#include "../../source/packages/peach-engine/native/core/style/gradient_style.h"
#include "../../source/packages/peach-engine/native/core/style/peach_core_closure_fields.h"
#include "../../source/packages/peach-engine/native/scene_table.h"
#include "../../source/packages/peach-engine/native/text/text_record.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <vector>

// no element of this page has a background image or a variable font
std::optional<SkBlendMode> peach_style_store::backgroundBlendMode(std::string_view) { return std::nullopt; }
std::optional<peach_style_store::BackgroundPositionComponent>
peach_style_store::parseBackgroundPositionComponent(std::string_view) { return std::nullopt; }
std::vector<peach_font_axis> peach_text::fontVariationAxes(std::string_view) { return {}; }

namespace peach_core_impl {

void CssHost::apply(int slot, std::span<const peach_style_entry> entries, bool& layout, bool& transform,
                    const std::shared_ptr<const peach::css::ComputedStyle>& initial) {
  applyEntries(slot, entries, layout, transform, initial);
}
void CssHost::setAnimatedDashOffset(int, const std::optional<peach::css::LengthPair>&) {}

}  // namespace peach_core_impl

namespace {

using namespace peach::css;
using namespace peach_core_impl;
using Declarations = std::vector<std::pair<std::string_view, std::string_view>>;

// an effect of 200 ms is set at 1000. the frame that draws it first is shown at 1060 and mounts the page until the next
constexpr double kSet = 1000, kFirst = 1060, kSecond = 1200, kThird = 1210, kInterval = 10, kDuration = 200;

void check(bool passed, const char* effect, const char* what, double got) {
  if (passed) return;
  std::fprintf(stderr, "failed: %s: %s, got %g\n", effect, what, got);
  std::exit(1);
}

bool near(double a, double b) { return std::abs(a - b) < 1e-3; }

// what a surface does for the styles of its one box
class Box final : public CssHost {
 public:
  Box() : CssHost(state_, style_) {
    doubles_[peach_scene::kWidth] = 100;
    doubles_[peach_scene::kHeight] = 400;
  }

  std::optional<double> opacity;
  std::vector<double> played;
  std::vector<peach_css_motion_kind> heard;
  bool layers = false;

  const peach_device& device() const override { return device_; }
  int container() const override { return 0; }
  int root() const override { return 0; }
  int resolve(peach_node) const override { return 0; }
  bool live(int) const override { return true; }
  peach_node handle(int) const override { return {}; }
  peach_node_kind kind(int) const override { return {}; }
  bool generated(int) const override { return false; }
  const int32_t* integers(int) const override { return integers_.data(); }
  const double* doubles(int) const override { return doubles_.data(); }
  int parent(int) const override { return -1; }
  int firstChild(int) const override { return -1; }
  int nextSibling(int) const override { return -1; }
  std::string_view text(int) const override { return {}; }
  const peach_core_style::Authored& authoredLayout(int) const override { std::abort(); }
  bool isScrollContainer(int) const override { return false; }
  bool inTransaction() const override { return false; }
  void requestFrame() override {}
  void settleLayout() override {}

  uint64_t topologyRevision() const override { return 0; }
  uint32_t generation(int) const override { return 1; }
  bool hiddenByParent(int) const override { return false; }
  bool hasTextField(int) const override { return false; }
  bool hasSelection(int) const override { return false; }
  uint32_t domOwnListen(int) const override { return 0; }
  bool commitGenerated(std::span<CssGeneratedEdit>) override { return false; }
  bool setGeneratedText(int, std::string_view) override { return false; }
  void setSingleLinePlaceholder(int) override {}
  bool setCentersContent(int, bool) override { return false; }
  bool setOutsideMarker(int, bool) override { return false; }
  void setControlIntrinsicSize(int, float, float) override {}
  bool setInlineStaticPosition(int, bool) override { return false; }
  bool setStyleContainingBlock(int, bool) override { return false; }
  bool containedContentSize(int, double[2]) const override { return false; }
  int fixedContainingBlock(int) const override { return -1; }
  bool formsFixedContainingBlock(int) const override { return false; }
  void contentInsets(int, double[4], double[4]) const override {}
  uint8_t scrollAxes(int) const override { return 0; }
  double scrollExtent(int, bool) const override { return 0; }
  void invalidateSnapAreas() override {}
  void applyEntries(int, std::span<const peach_style_entry> entries, bool&, bool&,
                    const std::shared_ptr<const ComputedStyle>&) override {
    for (const auto& entry : entries) if (entry.field == PEACH_FIELD_opacity) opacity = entry.value[0];
  }
  void layoutChanged(int) override {}
  void layersChanged(int) override {}
  void hitSlopChanged(int, const std::array<double, 4>&) override {}
  void textFieldMetricsChanged(int) override {}
  void overflowClipChanged(int, const peach_scene::OverflowClipStyle&) override {}
  void positionProjectionChanged() override {}
  void setZeroStacking(int, bool, uint8_t) override {}
  bool presentMotion(int, peach_motion_property, const peach_kernel* kernel, const uint32_t*, uint32_t) override {
    if (kernel && layers) played.push_back(kernel->pool[0]);
    return layers;
  }
  void setVector(int, std::span<const double>) override {}
  void setBackgroundCanvas(int, const std::optional<peach_style_store::BackgroundCanvas>&) override {}
  bool setFonts(std::span<const CssFontSource>) override { return false; }
  std::optional<double> fontMetric(std::string_view, double, int, bool, CssFontMetric) override { return {}; }
  double now() const override { return kSet; }
  void animationFinished(int, uint32_t, double) override {}
  bool hearsMotion(int) const override { return true; }
  void motionEvent(int, peach_css_motion_kind kind, std::string_view, double) override { heard.push_back(kind); }
  std::array<double, 4> keyboardOverlay() const override { return {}; }
  void domElementState(int, const DomElementState&) override {}
  void finishRestyle(bool, bool) override {}
  void refresh() override {}

 private:
  CssState state_;
  CssStyle* style_ = nullptr;
  peach_device device_{};
  std::array<int32_t, 256> integers_{};
  std::array<double, 256> doubles_{};
};

class Page {
 public:
  Box box;

  Page() { document_.adopt(node_, "div"); }

  void transition(const Declarations& from, const Declarations& to) {
    const auto before = style(from), after = style(to);
    uint8_t filtered = 0;
    Records filters;
    bool transform = false;
    transitions_.update(box, node_.slot, kSet, before.get(), *after, transform, nullptr, false, false, 0, filtered, filters);
    events_.restyled(node_.slot);
  }

  void keyframes(const Declarations& from, const Declarations& to) {
    auto& made = sheet({from, to});
    made.frames = {{0, 0}, {1, 1}};
    made.keyframes = {{document_.atoms().intern("enter"), 0, 0, {0, 2}}};
    const SheetChunk* sheets[]{&made};
    check(queries_.synchronizeSheets(sheets), "keyframes", "the sheet is read", 0);
  }

  void animate(const Declarations& declarations, double time = kSet) {
    bool transform = false;
    animations_.update(box, node_, time, style(declarations), resolver_, queries_, inputs_, transform);
    events_.restyled(node_.slot);
  }

  void draw(double time, double interval = kInterval) {
    peach::setFrameClock(++frame_, time, interval);
    std::vector<int> moved;
    animations_.advance(box, time, moved);
    transitions_.advance(box, time, moved);
    events_.frame(box, time, [&](int slot, std::vector<CssMotion>& out) {
      transitions_.motions(slot, out);
      animations_.motions(slot, queries_, out);
    });
  }

  std::vector<double> times(double time) const {
    std::vector<double> times;
    animations_.times(node_.slot, time, queries_, times);
    transitions_.times(node_.slot, time, times);
    return times;
  }
  double left(double time) const {
    const auto running = times(time);
    return running.empty() ? 0 : running.back();
  }

 private:
  // a sheet of its own for each list of declarations, as the resolver keeps what it read of one
  SheetChunk& sheet(const std::vector<Declarations>& blocks) {
    auto& made = sheets_.emplace_back();
    made.identity = sheets_.size();
    for (const auto& declarations : blocks) {
      made.blocks.push_back({uint32_t(made.declarations.size()), uint32_t(declarations.size())});
      for (const auto& [name, value] : declarations) {
        const auto tokens = tokenizeValue(value);
        made.declarations.push_back({0, 0, document_.atoms().intern(name),
                                     {uint32_t(made.tokens.size()), uint32_t(tokens->size())}});
        for (const auto& token : *tokens)
          made.tokens.push_back({TokenKind(uint8_t(token.kind) + 1), 0, document_.atoms().intern(token.text), token.number});
      }
    }
    return made;
  }
  std::shared_ptr<const ComputedStyle> style(const Declarations& declarations) {
    const MatchedBlock blocks[]{{&sheet({declarations}), 0}};
    return resolver_.computeTransient(blocks, document_.atoms(), {.tag = "div"}, {}, inputs_);
  }

  const Node node_{0, 1};
  StyleDocument document_;
  StyleQueries queries_{document_};
  ValueResolver resolver_;
  StyleInputs inputs_;
  std::deque<SheetChunk> sheets_;
  CssTransitions transitions_;
  CssAnimations animations_;
  CssMotionEvents events_;
  uint64_t frame_ = 0;
};

// what every effect has left after each of its first pictures
void keepsItsWay(Page& page, const char* effect) {
  check(near(page.left(kSet), kDuration), effect, "all of it is left as it is set", page.left(kSet));
  page.draw(kFirst);
  check(near(page.left(kFirst), kDuration - kInterval), effect, "its first picture is one step on its way", page.left(kFirst));
  page.draw(kSecond);
  check(near(page.left(kSecond), kDuration - 2 * kInterval), effect, "the second is one step further", page.left(kSecond));
  page.draw(kThird);
  check(near(page.left(kThird), kDuration - 3 * kInterval), effect, "the third is one step further", page.left(kThird));
  const double end = kThird + page.left(kThird);
  page.draw(end - 1);
  check(near(page.left(end - 1), 1), effect, "from there it keeps the display's time", page.left(end - 1));
  page.draw(end + 1);
  check(page.left(end + 1) == 0, effect, "it ends", page.left(end + 1));
}

void transitionsKeepTheirWay() {
  const std::pair<const char*, std::pair<Declarations, Declarations>> effects[]{
    {"an opacity transition", {{{"opacity", "0"}}, {{"opacity", "1"}, {"transition", "opacity 200ms linear"}}}},
    {"a translate transition", {{{"translate", "0 100%"}}, {{"translate", "0 0"}, {"transition", "translate 200ms linear"}}}},
    {"a filter transition", {{{"filter", "blur(8px)"}}, {{"filter", "blur(0px)"}, {"transition", "filter 200ms linear"}}}},
    {"a shadow transition",
     {{{"box-shadow", "0 0 0 #000"}}, {{"box-shadow", "0 0 8px #000"}, {"transition", "box-shadow 200ms linear"}}}},
  };
  for (const auto& [name, styles] : effects) {
    Page page;
    page.transition(styles.first, styles.second);
    keepsItsWay(page, name);
    const auto expected = std::vector{PEACH_CSS_TRANSITION_RUN, PEACH_CSS_TRANSITION_START, PEACH_CSS_TRANSITION_END};
    check(page.box.heard == expected, name, "its page hears one run, start and end", double(page.box.heard.size()));
  }
}

void animationsKeepTheirWay() {
  Page page;
  page.keyframes({{"opacity", "0"}, {"translate", "0 100%"}}, {{"opacity", "1"}, {"translate", "0 0"}});
  page.animate({{"animation", "enter 200ms linear"}});
  keepsItsWay(page, "a keyframes animation");
}

void picturesShowTheStep() {
  Page page;
  page.transition({{"opacity", "0"}}, {{"opacity", "1"}, {"transition", "opacity 200ms linear"}});
  page.draw(kFirst);
  page.draw(kSecond);
  check(near(*page.box.opacity, 0.1), "an opacity transition", "its second picture is a tenth in", *page.box.opacity);
}

void framesInTimeChangeNothing() {
  Page page;
  page.transition({{"opacity", "0"}}, {{"opacity", "1"}, {"transition", "opacity 200ms linear"}});
  // the commit's own frame can be shown at a time before the commit read its clock
  page.draw(kSet - 4);
  check(near(page.left(kSet - 4), kDuration), "a late commit", "its frame shows the start", page.left(kSet - 4));
  page.draw(kSet + 6);
  check(near(page.left(kSet + 6), kDuration - 10), "a frame in time", "it is one step on", page.left(kSet + 6));

  Page unpaced;
  unpaced.transition({{"opacity", "0"}}, {{"opacity", "1"}, {"transition", "opacity 200ms linear"}});
  unpaced.draw(kFirst, 0);
  check(near(unpaced.left(kFirst), 140), "a display of no known pace", "time counts from the commit", unpaced.left(kFirst));
}

void pausedRunsWait() {
  Page page;
  page.keyframes({{"opacity", "0"}}, {{"opacity", "1"}});
  page.animate({{"animation", "enter 200ms linear paused"}});
  page.draw(kFirst);
  page.draw(kSecond);
  page.animate({{"animation", "enter 200ms linear"}}, 5000);
  page.draw(5060);
  page.draw(5200);
  check(near(page.left(5200), kDuration - 2 * kInterval), "a resumed animation", "it goes on from its first picture", page.left(5200));
}

// core animation plays a run from the start it is given once
void layersPlayTheSettledStart() {
  for (const char* delay : {"0ms", "300ms"}) {
    Page page;
    page.box.layers = true;
    page.keyframes({{"opacity", "0"}}, {{"opacity", "1"}});
    const auto animation = "enter 200ms linear " + std::string(delay);
    page.animate({{"animation", animation}});
    page.draw(kFirst);
    check(page.box.played.empty(), delay, "no layer plays a start that can move", page.box.played.empty() ? 0 : page.box.played[0]);
    page.draw(kSecond);
    const double start = kSecond - 2 * kInterval + std::atof(delay);
    check(page.box.played.size() == 1 && near(page.box.played[0], start), delay, "the layer plays from its own start",
          page.box.played.empty() ? 0 : page.box.played[0]);
    page.draw(kThird);
    check(page.box.played.size() == 1, delay, "it is given once", double(page.box.played.size()));
  }
}

// getAnimations() finds an effect again by its number
void effectsKeepTheirNumbers() {
  Page page;
  page.keyframes({{"opacity", "0"}}, {{"opacity", "1"}});
  page.animate({{"animation", "enter 200ms linear"}});
  page.transition({{"translate", "0 100%"}, {"width", "10px"}},
                  {{"translate", "0 0"}, {"width", "20px"}, {"transition", "all 200ms linear"}});
  const auto set = page.times(kSet);
  check(set.size() == 9, "three effects", "each has its number, its end and what is left", double(set.size()));
  check(set[0] != set[3] && set[3] != set[6] && set[0] != set[6], "three effects", "no two share a number", set[0]);
  page.draw(kFirst);
  page.draw(kSecond);
  const auto drawn = page.times(kSecond);
  for (size_t at = 0; at < 9; at += 3) check(drawn.at(at) == set[at], "three effects", "a number stays", drawn[at]);
}

}  // namespace

int main() {
  transitionsKeepTheirWay();
  animationsKeepTheirWay();
  picturesShowTheStep();
  framesInTimeChangeNothing();
  pausedRunsWait();
  layersPlayTheSettledStart();
  effectsKeepTheirNumbers();
  std::puts("motion clock: 7 checks passed");
}
