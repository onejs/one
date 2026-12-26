#include "text_record.h"
#include "../../native/text/text_record.h"
#include "../../native/text/word_fade.h"
#include "../style/text_style.h"
#include "../mount/stream.h"
#include "../../native/scene_table.h"
#include "../../native/layout/layout.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <iterator>
#include <limits>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace peach_core_impl;
using namespace peach_scene;

extern "C" {
void peach_layout_mark_dirty(int32_t);
double* peach_layout_commit(double, double, double);
}

namespace {
using peach_text::Attributes;
constexpr peach_paragraph_props kDefaultProps{0, PEACH_ELLIPSIZE_TAIL, 0, 0, PEACH_ENUM_textAlign_COUNT,
    PEACH_ENUM_writingDirection_auto, 1, PEACH_ENUM_textAlignVertical_auto, PEACH_TEXT_METRICS_DEFAULT, 0};

struct MeasureBox {
  double width, height;
  peach_measure_mode widthMode, heightMode;
  size_t attachments = 0;
  bool operator==(const MeasureBox&) const = default;
};

struct Measurement {
  MeasureBox box;
  peach_text_layout metrics;
  bool singleLine = false;
  std::vector<peach_rect> attachments;
};

constexpr size_t kMeasurementKeys = 2048;
constexpr size_t kMeasurementKeyBytes = 8192;
constexpr size_t kMeasurementAttachments = 16;

struct MeasurementCache {
  using Entries = std::unordered_map<std::string, std::vector<Measurement>>;
  Entries entries;
  std::deque<Entries::iterator> order;
  std::string scratch;

  void writeKey(const peach_text_record& record, const peach_device& device) {
    scratch.clear();
    if (record.len > kMeasurementKeyBytes || record.run_count > kMeasurementKeyBytes / 50) return;
    scratch.reserve(record.len + 64 + record.run_count * 72);
    const auto append = [&key = scratch](const auto& value) {
      key.append(reinterpret_cast<const char*>(&value), sizeof value);
    };
    append(device.personality);
    append(device.scale);
    append(record.len);
    scratch.append(record.utf8, record.len);
    const auto& props = record.paragraph;
    append(props.number_of_lines);
    append(props.ellipsize_mode);
    append(props.adjusts_font_size_to_fit);
    append(props.minimum_font_scale);
    append(props.text_align);
    append(props.writing_direction);
    append(props.include_font_padding);
    append(props.text_align_vertical);
    append(props.metrics);
    for (size_t index = 0; index < record.run_count; ++index) {
      const auto& run = record.runs[index];
      append(run.kind);
      append(run.start);
      append(run.end);
      append(run.font);
      const auto [padding, joined] = peach_text::pillSpacing(record.runs, index);
      append(padding);
      if (padding > 0) append(joined);
      append(run.letter_spacing);
      append(run.line_height);
      append(run.transform);
      append(run.allow_font_scaling);
      append(run.dynamic_type_ramp);
      append(run.font_size_specified);
      append(run.max_font_size_multiplier);
      if (run.kind == PEACH_TEXT_RUN_ATTACHMENT) append(run.attachment_size);
    }
    if (scratch.size() > kMeasurementKeyBytes) scratch.clear();
  }

  const Measurement* find(const MeasureBox& box) const {
    const auto found = entries.find(scratch);
    if (found == entries.end()) return nullptr;
    for (const auto& value : found->second) {
      if (value.box == box || (value.singleLine && !box.attachments && value.box.width < box.width))
        return &value;
    }
    return nullptr;
  }

  void store(std::string& key, Measurement value) {
    if (key.empty() || value.box.attachments > kMeasurementAttachments) return;
    // keep the eviction iterators valid through insert-before-evict
    if (entries.empty()) entries.reserve(kMeasurementKeys + 1);
    auto [entry, inserted] = entries.try_emplace(std::move(key));
    if (inserted) {
      order.push_back(entry);
      if (order.size() > kMeasurementKeys) {
        entries.erase(order.front());
        order.pop_front();
      }
    }
    auto& widths = entry->second;
    for (const auto& cached : widths)
      if (cached.box == value.box) return;
    if (widths.size() == 3) widths.erase(widths.begin());
    widths.push_back(std::move(value));
  }

  void clear() {
    order.clear();
    entries.clear();
    scratch.clear();
  }
};

bool finiteMetrics(const peach_text_layout& value) {
  return std::isfinite(value.width) && std::isfinite(value.height) && std::isfinite(value.first_baseline) &&
      std::isfinite(value.last_baseline) && std::isfinite(value.first_line_ascender);
}

double clampMeasure(double value, double bound, peach_measure_mode mode) {
  if (mode == PEACH_MEASURE_EXACTLY) return bound;
  return mode == PEACH_MEASURE_AT_MOST ? std::min(value, bound) : value;
}

}  // namespace

struct peach_core_impl::TextModel : peach_text::TextRecords {
  struct Fade {
    peach_surface surface;
    peach_text::WordFade animation;
    std::vector<peach_text::WordFadeSpan> ink;
    size_t start = SIZE_MAX;
  };
  std::unordered_map<peach_node, Fade> fades;
  bool (*reduceMotion)(void*) = nullptr;
  std::vector<peach_paragraph_props> props;
  peach_text_shaper shaper{};
  TextIntrinsicShaper intrinsic;
  MeasurementCache measurements;
  bool clampsWidth = false;
  void (*retireParagraph)(void*, peach_node) = nullptr;
  void (*prepareDetachedParagraph)(void*, const peach_text_record*) = nullptr;
  // hands the host each font as css or a record first reaches it, ahead of any measure, so it can load them meanwhile
  void (*prepareFonts)(void*, const peach_font*, size_t) = nullptr;
  size_t announcedFonts = 0;
  // room for a measure's attachment frames, which the host writes in run order
  std::vector<peach_rect> attachments;
  struct InlineParagraph { size_t count = 0; bool queued = false; };
  std::unordered_map<int, InlineParagraph> inlineParagraphs;
  std::priority_queue<int, std::vector<int>, std::greater<int>> pendingPlacements;
  void queuePlacement(int slot, size_t count = 0) {
    auto it = count ? inlineParagraphs.try_emplace(slot).first : inlineParagraphs.find(slot);
    if (it == inlineParagraphs.end()) return;
    if (count) it->second.count = count;
    if (!std::exchange(it->second.queued, true)) pendingPlacements.push(slot);
  }
  std::unordered_set<int> preparedDetachedText;
  // root Texts whose host measure failed during this layout, with the status
  std::vector<std::pair<int, peach_status>> failures;
};

namespace {
TextModel& model(peach_core* core) { return *core->textModel; }

peach_status measureRecord(peach_core* core, const peach_text_record& record,
    const MeasureBox& proposal, peach_text_layout& out) {
  auto& m = model(core);
  auto& cache = m.measurements;
  const bool intrinsic = m.intrinsic.measure && !proposal.attachments;
  auto box = proposal;
  if (intrinsic) {
    box.width = proposal.widthMode == PEACH_MEASURE_UNDEFINED
        ? std::numeric_limits<double>::max() : proposal.width;
    box.widthMode = PEACH_MEASURE_AT_MOST;
    box.heightMode = PEACH_MEASURE_UNDEFINED;
  } else if (box.widthMode == PEACH_MEASURE_UNDEFINED) {
    box.width = 0;
  }
  if (box.heightMode == PEACH_MEASURE_UNDEFINED) box.height = 0;
  cache.writeKey(record, core->active->device);
  if (const auto* cached = cache.find(box)) {
    auto* frames = out.attachments;
    if (frames) std::copy(cached->attachments.begin(), cached->attachments.end(), frames);
    out = cached->metrics;
    out.attachments = frames;
  } else {
    auto key = std::move(cache.scratch);
    bool singleLine = false;
    if (intrinsic) {
      const auto value = m.intrinsic.measure(m.shaper.user, &record, box.width);
      out = value.metrics;
      singleLine = value.singleLine;
    } else {
      const auto status = m.shaper.measure(m.shaper.user, &record,
          proposal.width, proposal.widthMode, proposal.height, proposal.heightMode, &out);
      if (status != PEACH_OK) return status;
    }
    if (!finiteMetrics(out)) return PEACH_E_HOST;
    Measurement value{box, out, singleLine, {}};
    value.metrics.attachments = nullptr;
    if (out.attachments && proposal.attachments <= kMeasurementAttachments)
      value.attachments.assign(out.attachments, out.attachments + proposal.attachments);
    cache.store(key, std::move(value));
    if (key.capacity() > cache.scratch.capacity()) cache.scratch.swap(key);
  }
  if (intrinsic) {
    out.width = clampMeasure(out.width, proposal.width, proposal.widthMode);
    out.height = clampMeasure(out.height, proposal.height, proposal.heightMode);
  }
  return PEACH_OK;
}

bool isDetached(peach_core* core, int slot, int container) {
  for (int at = slot; at >= 0; at = core->table->integers(at)[kParent])
    if (at == container) return false;
  return true;
}

void announceFonts(TextModel& m) {
  if (!m.prepareFonts || m.fonts.size() <= m.announcedFonts) return;
  std::vector<peach_font> fonts;
  for (size_t font = m.announcedFonts; font < m.fonts.size(); ++font) fonts.push_back(static_cast<peach_font>(font + 1));
  m.announcedFonts = m.fonts.size();
  m.prepareFonts(m.shaper.user, fonts.data(), fonts.size());
}

void copy4(float* to, const float* from) { std::memcpy(to, from, 4 * sizeof(float)); }

// a node's own fields over the attributes it inherits
Attributes apply(peach_core* core, int slot, Attributes a, bool span) {
  const auto& face = textStyleFace(core->textStyles, core, slot);
  const auto& cold = core->cold[slot];
  const uint32_t set = face.set;
  if (set & kSetColor) copy4(a.color, cold.color);
  if (set & kSetFillColor) copy4(a.color, face.textFillColor);
  if (set & kSetFontSize) {
    a.fontSize = cold.fontSize;
    a.fontSizeSpecified = true;
  }
  if (set & kSetFontWeight) a.weight = static_cast<uint32_t>(face.fontWeight);
  if (set & kSetFontStyle) a.italic = face.fontStyle == PEACH_ENUM_fontStyle_italic;
  if (set & kSetFontFamily) a.family = face.fontFamily;
  if (set & kSetFontVariationSettings) a.variation = face.fontVariationSettings;
  if (set & kSetFontVariant) a.variant = face.fontVariant;
  if (set & kSetLineHeight) a.lineHeight = face.lineHeight;
  if (set & kSetLetterSpacing) a.letterSpacing = face.letterSpacing;
  if (set & kSetDecorationLine) a.decoration = face.textDecorationLine;
  if (set & kSetDecorationStyle) a.decorationStyle = face.textDecorationStyle;
  if (set & kSetDecorationColor) copy4(a.decorationColor, face.textDecorationColor);
  if (set & kSetShadowColor) copy4(a.shadowColor, face.textShadowColor);
  if (set & kSetShadowOffset) {
    a.shadowOffset[0] = face.textShadowOffsetX;
    a.shadowOffset[1] = face.textShadowOffsetY;
  }
  if (set & kSetShadowRadius) a.shadowRadius = face.textShadowRadius;
  if (set & kSetTextTransform) a.transform = face.textTransform;
  if (set & kSetAllowFontScaling) a.allowFontScaling = face.allowFontScaling;
  if (set & kSetMaxFontSizeMultiplier) a.maxFontSizeMultiplier = face.maxFontSizeMultiplier;
  if (set & kSetDynamicTypeRamp) a.dynamicTypeRamp = face.dynamicTypeRamp;
  // a paragraph's opacity and background belong to its view (BaseParagraphProps);
  // a nested Text's apply to its runs
  if (span) {
    const double opacity = core->table->doubles(slot)[kOpacity];
    if (opacity != 1) a.opacity = opacity;
    if (core->table->integers(slot)[kPaintBits] & kPaintFill) {
      copy4(a.background, core->table->floats(slot) + kFill);
      const double radius = core->table->doubles(slot)[kRadii];
      a.backgroundRadius = std::isfinite(radius) && radius > 0 ? radius : 0;
      a.backgroundPaddingX = peach_layout_style::textBackgroundPadding(cold.layout());
    }
  }
  return a;
}

void prepareDetachedText(peach_core* core, int slot) {
  if (core->table->slot(slot).kind == PEACH_NODE_TEXT) {
    textPrepare(core, slot);
    model(core).preparedDetachedText.insert(slot);
    return;
  }
  for (int child = core->table->integers(slot)[kFirstChild]; child >= 0;
       child = core->table->integers(child)[kNextSibling])
    prepareDetachedText(core, child);
}

bool dirty(peach_core* core, int slot, size_t& attachmentCount) {
  bool changed = core->cold[slot].textDirty;
  core->cold[slot].textDirty = false;
  for (int child = core->table->integers(slot)[kFirstChild]; child >= 0;
       child = core->table->integers(child)[kNextSibling]) {
    if (core->table->slot(child).kind == PEACH_NODE_TEXT) {
      changed = dirty(core, child, attachmentCount) || changed;
    } else if (model(core).shaper.measure) {
      ++attachmentCount;
      prepareDetachedText(core, child);
      changed = peach_layout::measureDetached(child) || changed;
    }
  }
  return changed;
}

class Slots final : public peach_text::TextSlots {
 public:
  explicit Slots(peach_core* value) : core(value) {}
  peach_node handle(int slot) const override { return core->table->handle(slot); }
  int firstChild(int slot) const override { return core->table->integers(slot)[kFirstChild]; }
  int nextSibling(int slot) const override { return core->table->integers(slot)[kNextSibling]; }
  bool isText(int slot) const override { return core->table->slot(slot).kind == PEACH_NODE_TEXT; }
  std::string_view text(int slot) const override { return core->cold[slot].text; }
  Attributes attributes(int slot, Attributes inherited, bool span) const override {
    return apply(core, slot, inherited, span);
  }
  void attachmentSize(int slot, double* size) const override {
    if (model(core).shaper.measure) peach_layout::layoutSize(slot, size);
    else {
      const auto* d = core->table->doubles(slot);
      size[0] = d[kWidth];
      size[1] = d[kHeight];
    }
  }
 private:
  peach_core* core;
};
}  // namespace

namespace peach_core_impl {
TextModel* textModelCreate() { return new TextModel; }
void textModelDestroy(TextModel* model) { delete model; }
bool atomValid(peach_core* core, uint32_t atom) { return atom < model(core).atoms.size(); }
uint32_t textAtom(peach_core* core, std::string_view text) {
  return model(core).atom(text);
}
std::string_view atomString(peach_core* core, uint32_t atom) { return model(core).atoms[atom]; }

bool textSpan(peach_core* core, int slot) {
  const int parent = core->table->integers(slot)[kParent];
  return parent >= 0 && core->table->slot(parent).kind == PEACH_NODE_TEXT;
}

int textMountParent(peach_core* core, int slot) {
  int parent = core->table->integers(slot)[kParent];
  if (parent < 0 || core->table->integers(parent)[kPaintKind] != kKindSkip ||
      !model(core).shaper.measure) return parent;
  while (parent >= 0 && core->table->integers(parent)[kPaintKind] == kKindSkip)
    parent = core->table->integers(parent)[kParent];
  return parent;
}

void textLayoutBegin(peach_core* core) {
  auto& m = model(core);
  m.preparedDetachedText.clear();
  std::vector<int32_t> paragraphs;
  paragraphs.reserve(core->active->textDirty.size());
  for (int slot : core->active->textDirty) {
    if (!live(core, slot) || !core->cold[slot].textDirty) continue;
    if (textSpan(core, slot)) {
      if (!m.inlineParagraphs.empty()) m.inlineParagraphs.erase(slot);
      do { slot = core->table->integers(slot)[kParent]; } while (textSpan(core, slot));
    }
    paragraphs.push_back(slot);
  }
  core->active->textDirty.clear();
  std::sort(paragraphs.begin(), paragraphs.end());
  paragraphs.erase(std::unique(paragraphs.begin(), paragraphs.end()), paragraphs.end());
  const int container = slotOf(core, core->active->container);
  for (int slot : paragraphs) {
    textPrepare(core, slot);
    if (m.prepareDetachedParagraph && container >= 0 && !peach_layout::inBlockFlow(slot) &&
        isDetached(core, slot, container))
      core->active->detachedText.push_back(core->table->handle(slot));
  }
  announceFonts(m);
}

void textPrepareFace(peach_core* core, int slot) {
  auto& m = model(core);
  if (!m.prepareFonts) return;
  m.intern(apply(core, slot, Attributes{}, false));
  announceFonts(m);
}

bool prepareDetachedTextSlice(peach_core* core) {
  auto& pending = core->active->detachedText;
  if (pending.empty()) return true;
  auto& m = model(core);
  const int container = slotOf(core, core->active->container);
  using Clock = std::chrono::steady_clock;
  const auto deadline = Clock::now() + std::chrono::microseconds(700);
  do {
    const auto handle = pending.back();
    pending.pop_back();
    const int slot = surfaceSlot(core, handle);
    if (slot < 0 || !live(core, slot) || !isDetached(core, slot, container)) continue;
    if (const auto* record = m.read(slot)) m.prepareDetachedParagraph(m.shaper.user, record);
  } while (!pending.empty() && Clock::now() < deadline);
  return pending.empty();
}

void textAttachmentLayoutChanged(peach_core* core, int slot) {
  if (model(core).inlineParagraphs.empty()) return;
  for (int parent = core->table->integers(slot)[kParent]; parent >= 0;
      parent = core->table->integers(parent)[kParent]) {
    if (core->table->slot(parent).kind != PEACH_NODE_TEXT) continue;
    markTextDirty(core, parent);
    break;
  }
}

void textPrepare(peach_core* core, int slot) {
  auto& m = model(core);
  if (textSpan(core, slot) || m.preparedDetachedText.contains(slot)) return;
  if (peach_layout::inBlockFlow(slot)) {
    core->cold[slot].textDirty = false;
    m.inlineParagraphs.erase(slot);
    return;
  }
  auto props = static_cast<size_t>(slot) < m.props.size() ? m.props[slot] : kDefaultProps;
  const auto& face = textStyleFace(core->textStyles, core, slot);
  props.text_align = face.textAlign;
  props.writing_direction = face.writingDirection;
  props.include_font_padding = face.includeFontPadding;
  props.text_align_vertical = face.textAlignVertical;
  if (props.metrics == PEACH_TEXT_METRICS_DEFAULT)
    props.metrics = core->active->device.personality == PEACH_PERSONALITY_ANDROID ? PEACH_TEXT_METRICS_ANDROID : PEACH_TEXT_METRICS_FABRIC;
  size_t attachmentCount = 0;
  const auto change = m.update(Slots(core), slot, props, dirty(core, slot, attachmentCount));
  if (change != peach_text::TextChange::same) {
    markLayoutPaint(core, slot);
    layersChanged(core, slot);
    paintChanged(core, slot);
  }
  if (attachmentCount) {
    m.queuePlacement(slot, attachmentCount);
  } else if (!m.inlineParagraphs.empty()) {
    m.inlineParagraphs.erase(slot);
  }
  if (m.shaper.measure) {
    const int policy = 1 | peach_layout::kMeasureHost |
        (m.clampsWidth ? peach_layout::kMeasureHostClampedWidth : 0);
    peach_layout_text_policy(slot, policy, core->active->device.scale);
    if (change == peach_text::TextChange::metrics) peach_layout_mark_dirty(slot);
  } else {
    painterPrepareText(core, slot);
    markLayoutPaint(core, slot);
  }
}
const peach_text_record* textRecord(peach_core* core, int slot) {
  return model(core).read(slot);
}

void textInsetsSettle(peach_core* core, int slot) {
  auto& text = model(core);
  auto& records = text.records;
  if (static_cast<size_t>(slot) < records.size() && records[slot].built) {
    auto& view = records[slot].view;
    double content[4]{}, border[4]{};
    peach_layout::contentInsets(slot, content, border);
    if (std::memcmp(content, view.content_insets, sizeof content) ||
        std::memcmp(border, view.border_insets, sizeof border)) {
      std::memcpy(view.content_insets, content, sizeof content);
      std::memcpy(view.border_insets, border, sizeof border);
      view.paint_revision = ++text.revision;
      layersChanged(core, slot);
      paintChanged(core, slot);
    }
  }
}

bool textHasAttachments(peach_core* core) { return !model(core).inlineParagraphs.empty(); }

void textPlaceAttachments(peach_core* core, std::vector<peach_layout::NativeFrame>& frames, size_t firstFrame) {
  auto& m = model(core);
  if (m.inlineParagraphs.empty()) {
    m.pendingPlacements = {};
    return;
  }
  for (size_t i = firstFrame; i < frames.size(); ++i) m.queuePlacement(frames[i].slot);
  while (!m.pendingPlacements.empty()) {
    const int slot = m.pendingPlacements.top();
    m.pendingPlacements.pop();
    const auto paragraph = m.inlineParagraphs.find(slot);
    if (paragraph == m.inlineParagraphs.end() || !std::exchange(paragraph->second.queued, false)) continue;
    if (textSpan(core, slot)) continue;
    const auto count = paragraph->second.count;
    textInsetsSettle(core, slot);
    const auto* record = m.read(slot);
    const auto* insets = record->content_insets;
    double size[2];
    peach_layout::layoutSize(slot, size);
    const double width = std::max(0.0, size[0] - insets[1] - insets[3]);
    const double height = std::max(0.0, size[1] - insets[0] - insets[2]);
    m.attachments.assign(count, peach_rect{});
    peach_text_layout layout{};
    layout.attachments = m.attachments.data();
    layout.attachment_count = count;
    const bool measured = width > 0 && height > 0 &&
      measureRecord(core, *record, {width, height, PEACH_MEASURE_EXACTLY, PEACH_MEASURE_EXACTLY, count},
          layout) == PEACH_OK;
    size_t index = 0;
    for (size_t run = 0; run < record->run_count; ++run) {
      if (record->runs[run].kind != PEACH_TEXT_RUN_ATTACHMENT) continue;
      const int child = slotOf(core, record->runs[run].node);
      const auto& frame = m.attachments[index++];
      const bool clipped = !measured || frame.width <= 0 || frame.height <= 0;
      const bool wasClipped = core->cold[child].textAttachmentClipped;
      if (wasClipped != clipped) {
        core->cold[child].textAttachmentClipped = clipped;
        layersChanged(core, child);
      }
      if (clipped) {
        const double* previous = core->table->doubles(child);
        if (previous[kWidth] || previous[kHeight]) {
          frames.push_back({child, true, false, {previous[0], previous[1], previous[2], previous[3]}});
          const double empty[4]{};
          commitLayout(child, empty, 1e12, core->paintGen, core->boundsGen);
        }
        continue;
      }
      if (!peach_layout::placeDetached(child, frame.x + insets[3], frame.y + insets[0], wasClipped)) continue;
      const size_t first = frames.size();
      peach_layout::readNativeFrames(child, frames);
      for (size_t index = first; index < frames.size(); ++index) m.queuePlacement(frames[index].slot);
      const double* result = peach_layout_commit(core->paintGen, core->boundsGen, 1e12);
      core->paintGen = result[1];
      core->boundsGen = result[2];
    }
  }
}

const peach_font_descriptor* fontDescriptor(peach_core* core, peach_font font) {
  auto& fonts = model(core).fonts;
  return font && font <= fonts.size() ? &fonts[font - 1].descriptor : nullptr;
}

void textRecordRetire(peach_core* core, int slot) {
  auto& m = model(core);
  if (!m.fades.empty()) m.fades.erase(core->table->handle(slot));
  m.inlineParagraphs.erase(slot);
  if (m.retireParagraph && static_cast<size_t>(slot) < m.records.size()) {
    const peach_node node = m.records[slot].view.node;
    if (node) m.retireParagraph(m.shaper.user, node);
  }
  m.retire(slot);
  if (static_cast<size_t>(slot) < m.props.size()) m.props[slot] = kDefaultProps;
}

void textParagraphApply(peach_core* core, int slot, const uint8_t* bytes, size_t len) {
  auto& props = model(core).props;
  if (props.size() <= static_cast<size_t>(slot)) props.resize(capacity(core), kDefaultProps);
  if (len == sizeof(peach_paragraph_props)) std::memcpy(&props[slot], bytes, len);
  markTextDirty(core, slot);
}

const peach_text_shaper* textShaper(peach_core* core) {
  const auto& shaper = model(core).shaper;
  return shaper.measure ? &shaper : nullptr;
}

void textSetFadeMotionQuery(peach_core* core, bool (*reduceMotion)(void*)) {
  model(core).reduceMotion = reduceMotion;
}

void textQueueFade(peach_core* core, peach_node node, size_t start) {
  auto& m = model(core);
  if (!m.reduceMotion) return;
  const SurfaceScope scope(core, node);
  if (!scope) return;
  const int slot = surfaceSlot(core, node);
  if (slot < 0) return;
  auto& fade = m.fades.try_emplace(node, TextModel::Fade{core->active->surface}).first->second;
  if (fade.ink.empty() && fade.start == SIZE_MAX) {
    paintChanged(core, slot);
    layersChanged(core, slot);
  }
  fade.start = std::min(start, fade.start);
}

bool textHasFades(peach_core* core) {
  for (const auto& [node, fade] : model(core).fades)
    if (fade.surface == core->active->surface && (fade.start != SIZE_MAX || !fade.ink.empty()))
      return true;
  return false;
}

bool textFadeActive(peach_core* core, peach_node node) {
  const auto& fades = model(core).fades;
  const auto found = fades.find(node);
  return found != fades.end() && (found->second.start != SIZE_MAX || !found->second.ink.empty());
}

static void sampleFade(const peach_text_record& record, TextModel::Fade& fade, double time) {
  fade.animation.limit(record.len);
  fade.animation.prune(time);
  if (fade.start < record.len) fade.animation.append({record.utf8, record.len}, fade.start, time);
  fade.start = SIZE_MAX;
  fade.animation.sample(time, fade.ink);
}

void textVisitFades(peach_core* core, peach_surface surface, void* user,
    void (*apply)(void*, peach_node, std::span<const peach_text::WordFadeSpan>)) {
  if (!core) return;
  auto& m = model(core);
  if (m.fades.empty()) return;
  const SurfaceScope scope(core, surface);
  if (!scope || !textHasFades(core)) return;
  const bool reduce = m.reduceMotion(m.shaper.user);
  const double time = core->active->time;
  for (auto entry = m.fades.begin(); entry != m.fades.end();) {
    auto& [node, fade] = *entry;
    if (fade.surface != surface) {
      ++entry;
      continue;
    }
    const auto* record = textRecord(core, surfaceSlot(core, node));
    if (record && !reduce) sampleFade(*record, fade, time);
    else fade.ink.clear();
    apply(user, node, fade.ink);
    if (fade.ink.empty()) entry = m.fades.erase(entry);
    else ++entry;
  }
}

peach_status textMeasure(peach_core* core, int slot, double width, int widthMode, double height, int heightMode,
    double* out) {
  auto& m = model(core);
  const peach_text_record* record = m.shaper.measure ? textRecord(core, slot) : nullptr;
  if (!record) return PEACH_E_STATE;
  peach_text_layout layout{};
  const peach_status status = measureRecord(core, *record,
      {width, height, static_cast<peach_measure_mode>(widthMode), static_cast<peach_measure_mode>(heightMode)}, layout);
  using namespace peach_layout;
  const double values[] = {layout.width, layout.height, layout.first_baseline, layout.last_baseline,
      layout.first_line_ascender};
  static_assert(std::size(values) == kHostMeasureResultCount);
  // a failed measure lays the node out empty and reports once per layout,
  // never as the commit's status
  if (status != PEACH_OK) {
    std::fill(out, out + kHostMeasureResultCount, 0.0);
    if (std::none_of(m.failures.begin(), m.failures.end(), [&](const auto& f) { return f.first == slot; }))
      m.failures.emplace_back(slot, status);
    return PEACH_OK;
  }
  std::copy(std::begin(values), std::end(values), out);
  return PEACH_OK;
}
}  // namespace peach_core_impl

void peach_core_impl::textFailuresReport(peach_core* core) {
  auto& failures = model(core).failures;
  for (const auto& [slot, status] : failures) {
    if (!live(core, slot)) continue;
    peach_event value{PEACH_EVENT_TEXT_FAILED, core->active->surface, core->table->handle(slot), core->active->time};
    std::memcpy(&value.data, &status, sizeof status);
    event(core, value);
  }
  failures.clear();
}

extern "C" peach_status peach_core_atom(peach_core* core, const char* utf8, size_t len, peach_atom* out) {
  if (!core || !out || (!utf8 && len) || !validUtf8(utf8, len)) return PEACH_E_INVALID;
  *out = textAtom(core, std::string_view(utf8 ? utf8 : "", len));
  return PEACH_OK;
}

extern "C" peach_status peach_core_atom_string(peach_core* core, peach_atom atom, const char** utf8, size_t* len) {
  if (!core || !utf8 || !len || !atomValid(core, atom)) return PEACH_E_INVALID;
  const auto& text = model(core).atoms[atom];
  *utf8 = text.data();
  *len = text.size();
  return PEACH_OK;
}

extern "C" peach_status peach_font_read(peach_core* core, peach_font font, const peach_font_descriptor** out) {
  if (!core || !out) return PEACH_E_INVALID;
  *out = fontDescriptor(core, font);
  return *out ? PEACH_OK : PEACH_E_INVALID;
}

extern "C" peach_status peach_txn_set_paragraph(peach_txn* txn, peach_node node, const peach_paragraph_props* props) {
  if (!txn) return PEACH_E_INVALID;
  if (!props) props = &kDefaultProps;
  const int slot = slotOf(txn->core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (txn->core->table->slot(slot).kind != PEACH_NODE_TEXT || props->ellipsize_mode > PEACH_ELLIPSIZE_CLIP ||
      props->adjusts_font_size_to_fit > 1 || props->selectable > 1 ||
      props->metrics > PEACH_TEXT_METRICS_ANDROID || !std::isfinite(props->minimum_font_scale) ||
      props->minimum_font_scale < 0 || props->minimum_font_scale > 1)
    return PEACH_E_INVALID;
  return txn->txn.payload(kPayloadParagraph, node, 0, props, sizeof *props);
}

extern "C" peach_status peach_text_record_read(peach_core* core, peach_node node, const peach_text_record** out) {
  if (!core || !out) return PEACH_E_INVALID;
  *out = nullptr;
  const int slot = slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot) || core->table->slot(slot).kind != PEACH_NODE_TEXT || textSpan(core, slot))
    return PEACH_E_INVALID;
  *out = textRecord(core, slot);
  return *out ? PEACH_OK : PEACH_E_STATE;
}

peach_status peach_core_impl::textSetShaper(peach_core* core, const peach_text_shaper* shaper,
    void (*retireParagraph)(void*, peach_node),
    void (*prepareDetachedParagraph)(void*, const peach_text_record*), bool clampsWidth,
    void (*prepareFonts)(void*, const peach_font*, size_t), TextIntrinsicShaper intrinsic) {
  if (!core || (shaper && (!shaper->measure || !shaper->hit || !shaper->rects))) return PEACH_E_INVALID;
  if (core->active->transaction || core->active->root) return PEACH_E_STATE;
  auto& m = model(core);
  m.shaper = shaper ? *shaper : peach_text_shaper{};
  m.intrinsic = shaper ? intrinsic : TextIntrinsicShaper{};
  m.measurements.clear();
  m.clampsWidth = shaper && clampsWidth;
  m.retireParagraph = shaper ? retireParagraph : nullptr;
  m.prepareDetachedParagraph = shaper ? prepareDetachedParagraph : nullptr;
  m.prepareFonts = shaper ? prepareFonts : nullptr;
  m.announcedFonts = 0;
  return PEACH_OK;
}

void peach_core_impl::textSeedMeasurement(peach_core* core, const peach_text_record& record,
    double maximum, const TextIntrinsicMeasurement& value) {
  auto& cache = model(core).measurements;
  if (!finiteMetrics(value.metrics)) return;
  cache.writeKey(record, core->active->device);
  cache.store(cache.scratch, {{maximum, 0, PEACH_MEASURE_AT_MOST, PEACH_MEASURE_UNDEFINED},
      value.metrics, value.singleLine, {}});
}

void peach_core_impl::textClearMeasurements(peach_core* core) {
  model(core).measurements.clear();
}

extern "C" peach_status peach_core_set_text_shaper(peach_core* core, const peach_text_shaper* shaper) {
  return peach_core_impl::textSetShaper(core, shaper, nullptr);
}

extern "C" peach_status peach_core_font_registered(peach_core* core, peach_atom family) {
  if (!core || !atomValid(core, family)) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  auto& m = model(core);
  m.measurements.clear();
  for (const int slot : core->active->textNodes) {
    if (static_cast<size_t>(slot) >= m.records.size()) continue;
    const auto& record = m.records[slot];
    if (record.built && std::any_of(record.runs.begin(), record.runs.end(),
            [&](const peach_text_run& run) { return m.fonts[run.font - 1].descriptor.family == family; })) {
      markTextDirty(core, slot);
      m.records[slot].built = false;
    }
  }
  relayout(core);
  return PEACH_OK;
}

extern "C" peach_status peach_core_text_invalidate(peach_core* core) {
  if (!core) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  textClearMeasurements(core);
  auto& records = model(core).records;
  for (const int slot : core->active->textNodes) {
    if (static_cast<size_t>(slot) < records.size()) records[slot].built = false;
    markTextDirty(core, slot);
  }
  relayout(core);
  return PEACH_OK;
}

extern "C" peach_status peach_text_range_rects(peach_core* core, peach_node node, size_t start, size_t end,
    peach_rect* out, size_t cap, size_t* count) {
  if (!core || !count || (!out && cap)) return PEACH_E_INVALID;
  *count = 0;
  const SurfaceScope scope(core, node);
  if (scope) settleLayout(core);
  const int slot = slotOf(core, node);
  if (slot >= 0 && live(core, slot) && peach_layout::inBlockFlow(slot)) {
    if (start > end || end > core->cold[slot].text.size()) return PEACH_E_INVALID;
    *count = painterTextRects(core, slot, start, end, out, cap);
    return PEACH_OK;
  }
  const peach_text_record* record;
  if (const peach_status status = peach_text_record_read(core, node, &record); status != PEACH_OK) return status;
  if (start > end || end > record->len) return PEACH_E_INVALID;
  const double* d = core->table->doubles(slot);
  const double* insets = record->content_insets;
  const auto& shaper = model(core).shaper;
  if (shaper.measure) {
    const peach_status status = shaper.rects(shaper.user, record, std::max(0.0, d[kWidth] - insets[1] - insets[3]),
        std::max(0.0, d[kHeight] - insets[0] - insets[2]), start, end, out, cap, count);
    if (status != PEACH_OK) return status;
  } else {
    *count = painterTextRects(core, slot, start, end, out, cap);
  }
  for (size_t index = 0; index < std::min(*count, cap); ++index) {
    out[index].x += insets[3];
    out[index].y += insets[0];
  }
  return PEACH_OK;
}
