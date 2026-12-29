#include "text_record.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace peach_text {
namespace {
bool isSpace(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
}

// RCTParseFontVariationSettings: quoted four-character axes with finite
// values, comma separated; any invalid part makes the whole string empty
std::vector<peach_font_axis> fontVariationAxes(std::string_view text) {
  size_t first = 0, last = text.size();
  while (first < last && isSpace(text[first])) ++first;
  while (last > first && isSpace(text[last - 1])) --last;
  const auto trimmed = text.substr(first, last - first);
  if (trimmed.empty() || trimmed == "normal") return {};
  std::map<uint32_t, double> axes;
  size_t at = 0;
  while (at < text.size()) {
    size_t i = at;
    while (i < text.size() && isSpace(text[i])) ++i;
    if (i + 6 > text.size() || (text[i] != '\'' && text[i] != '"')) return {};
    const char quote = text[i];
    uint32_t tag = 0;
    for (size_t k = 1; k <= 4; ++k) {
      const char c = text[i + k];
      if (c < 0x20 || c > 0x7e) return {};
      tag = tag << 8 | static_cast<uint8_t>(c);
    }
    if (text[i + 5] != quote) return {};
    i += 6;
    const size_t spaces = i;
    while (i < text.size() && isSpace(text[i])) ++i;
    if (i == spaces) return {};
    const size_t number = i;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) ++i;
    size_t digits = 0;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i, ++digits;
    if (i < text.size() && text[i] == '.') {
      ++i;
      while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i, ++digits;
    }
    if (!digits) return {};
    if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
      size_t exponent = i + 1;
      if (exponent < text.size() && (text[exponent] == '+' || text[exponent] == '-')) ++exponent;
      size_t exponentDigits = exponent;
      while (exponentDigits < text.size() && text[exponentDigits] >= '0' && text[exponentDigits] <= '9')
        ++exponentDigits;
      if (exponentDigits > exponent) i = exponentDigits;
    }
    const std::string literal(text.substr(number, i - number));
    const double value = std::strtod(literal.c_str(), nullptr);
    if (!std::isfinite(value)) return {};
    while (i < text.size() && isSpace(text[i])) ++i;
    if (i < text.size() && text[i] != ',') return {};
    const bool comma = i < text.size();
    if (comma) ++i;
    if (comma && i == text.size()) return {};
    axes[tag] = value;
    at = i;
  }
  std::vector<peach_font_axis> parsed;
  for (const auto& [tag, value] : axes) parsed.push_back({tag, value});
  return parsed;
}

namespace {
// RCTFontUtils' feature for each FontVariant bit
uint32_t variantTag(uint32_t bit) {
  static constexpr uint32_t kNamed[] = {0, PEACH_FONT_TAG('s', 'm', 'c', 'p'), PEACH_FONT_TAG('o', 'n', 'u', 'm'),
      PEACH_FONT_TAG('l', 'n', 'u', 'm'), PEACH_FONT_TAG('t', 'n', 'u', 'm'), PEACH_FONT_TAG('p', 'n', 'u', 'm')};
  if (bit < 6) return kNamed[bit];
  const uint32_t set = bit - 5;
  return PEACH_FONT_TAG('s', 's', '0' + set / 10, '0' + set % 10);
}

void copy4(float* to, const float* from) { std::memcpy(to, from, 4 * sizeof(float)); }
peach_text_run run(TextRecords& records, const Attributes& a, peach_node node, uint32_t start, uint32_t end) {
  peach_text_run r{};
  r.kind = PEACH_TEXT_RUN_TEXT;
  r.start = start;
  r.end = end;
  r.node = node;
  r.attachment_size[0] = r.attachment_size[1] = NAN;
  r.font = records.intern(a);
  copy4(r.color, a.color);
  r.color[3] = static_cast<float>(r.color[3] * a.opacity);
  copy4(r.background, a.background);
  r.background[3] = static_cast<float>(r.background[3] * a.opacity);
  r.background_radius = a.backgroundRadius;
  r.background_padding_x = a.backgroundPaddingX;
  r.letter_spacing = a.letterSpacing;
  r.line_height = a.lineHeight;
  r.decoration = a.decoration;
  r.decoration_style = a.decorationStyle;
  copy4(r.decoration_color, a.decorationColor);
  copy4(r.shadow_color, a.shadowColor);
  r.shadow_offset[0] = a.shadowOffset[0];
  r.shadow_offset[1] = a.shadowOffset[1];
  r.shadow_radius = a.shadowRadius;
  r.transform = a.transform;
  r.allow_font_scaling = a.allowFontScaling;
  r.dynamic_type_ramp = a.dynamicTypeRamp;
  r.font_size_specified = a.fontSizeSpecified;
  r.font_smoothing = a.fontSmoothing;
  r.max_font_size_multiplier = a.maxFontSizeMultiplier;
  return r;
}

void flatten(TextRecords& records, const TextSlots& slots, int slot, const Attributes& inherited, bool span, Record& record, int depth = 0) {
  if (depth > 128) return;
  const auto attributes = slots.attributes(slot, inherited, span);
  const auto text = slots.text(slot);
  if (!text.empty()) {
    const auto start = static_cast<uint32_t>(record.text.size());
    record.text += text;
    record.runs.push_back(run(records, attributes, slots.handle(slot), start, static_cast<uint32_t>(record.text.size())));
  }
  int steps = 0;
  for (int child = slots.firstChild(slot); child >= 0 && steps < 4096; child = slots.nextSibling(child), ++steps) {
    if (slots.isText(child)) { flatten(records, slots, child, attributes, true, record, depth + 1); continue; }
    const auto start = static_cast<uint32_t>(record.text.size());
    record.text += "\xEF\xBF\xBC";
    auto attachment = run(records, attributes, slots.handle(child), start, start + 3);
    attachment.kind = PEACH_TEXT_RUN_ATTACHMENT;
    slots.attachmentSize(child, attachment.attachment_size);
    record.runs.push_back(attachment);
  }
}
bool sameMetrics(const peach_text_run& a, const peach_text_run& b) {
  return a.kind == b.kind && a.start == b.start && a.end == b.end && a.node == b.node && a.font == b.font &&
         std::memcmp(a.attachment_size, b.attachment_size, sizeof a.attachment_size) == 0 &&
         std::memcmp(&a.letter_spacing, &b.letter_spacing, sizeof a.letter_spacing) == 0 &&
         std::memcmp(&a.line_height, &b.line_height, sizeof a.line_height) == 0 &&
         a.transform == b.transform && a.allow_font_scaling == b.allow_font_scaling &&
         a.dynamic_type_ramp == b.dynamic_type_ramp && a.font_size_specified == b.font_size_specified &&
         std::memcmp(&a.max_font_size_multiplier, &b.max_font_size_multiplier, sizeof(double)) == 0;
}
}
std::pair<double, bool> pillSpacing(const peach_text_run* runs, size_t index) {
  const auto& current = runs[index];
  if (current.kind == PEACH_TEXT_RUN_ATTACHMENT || current.end <= current.start ||
      !(current.background[3] > 0) || !(current.background_padding_x > 0))
    return {0.0, false};
  if (index == 0) return {current.background_padding_x, false};
  const auto& previous = runs[index - 1];
  const bool joined = previous.kind != PEACH_TEXT_RUN_ATTACHMENT &&
      previous.end > previous.start && previous.end == current.start &&
      previous.background_padding_x == current.background_padding_x &&
      previous.background_radius == current.background_radius &&
      std::ranges::equal(previous.background, current.background);
  return {current.background_padding_x, joined};
}
peach_font TextRecords::intern(const Attributes& a) {
  auto& m = *this;
  const FontKey key{a.family, a.weight, a.italic, a.fontSize, a.variant, a.variation};
  if (const auto found = m.fontIds.find(key); found != m.fontIds.end()) return found->second;
  auto& font = m.fonts.emplace_back();
  if (a.variation && a.variation < m.atoms.size()) font.axes = fontVariationAxes(m.atoms[a.variation]);
  for (uint32_t bit = 1; bit < 26; ++bit)
    if (a.variant & (1u << bit)) font.features.push_back({variantTag(bit), 1});
  font.descriptor = {a.family, a.weight, a.italic, a.fontSize, a.variant,
      static_cast<uint32_t>(font.axes.size()), font.axes.data(),
      static_cast<uint32_t>(font.features.size()), font.features.data()};
  const auto id = static_cast<peach_font>(m.fonts.size());
  m.fontIds.emplace(key, id);
  return id;
}

uint32_t TextRecords::atom(std::string_view text) {
  if (const auto found = atomIds.find(text); found != atomIds.end()) return found->second;
  const auto& stored = atoms.emplace_back(text);
  const auto id = static_cast<uint32_t>(atoms.size() - 1);
  atomIds.emplace(stored, id);
  return id;
}
TextChange TextRecords::update(const TextSlots& slots, int slot, const peach_paragraph_props& props, bool dirty) {
  if (slot < 0) return TextChange::same;
  if (records.size() <= static_cast<size_t>(slot)) records.resize(static_cast<size_t>(slot) + 1);
  auto& record = records[slot];
  if (!dirty && record.built) return TextChange::same;
  Record next;
  flatten(*this, slots, slot, Attributes{}, false, next);
  if (next.runs.empty()) next.runs.push_back(run(*this, slots.attributes(slot, Attributes{}, false), slots.handle(slot), 0, 0));
  bool metrics = !record.built || next.text != record.text || next.runs.size() != record.runs.size() ||
      std::memcmp(&props, &record.view.paragraph, sizeof props) != 0;
  for (size_t i = 0; !metrics && i < next.runs.size(); ++i)
    metrics = !sameMetrics(next.runs[i], record.runs[i]) ||
        pillSpacing(next.runs.data(), i) != pillSpacing(record.runs.data(), i);
  const bool paint = metrics || std::memcmp(next.runs.data(), record.runs.data(), next.runs.size() * sizeof(peach_text_run)) != 0;
  if (!paint) return TextChange::same;
  next.built = true;
  next.view = record.view;
  next.view.node = slots.handle(slot);
  if (metrics) next.view.revision = ++revision;
  next.view.paint_revision = ++revision;
  next.view.paragraph = props;
  record = std::move(next);
  record.view.utf8 = record.text.data();
  record.view.len = record.text.size();
  record.view.runs = record.runs.data();
  record.view.run_count = record.runs.size();
  return metrics ? TextChange::metrics : TextChange::paint;
}
const peach_text_record* TextRecords::read(int slot) const {
  return slot >= 0 && static_cast<size_t>(slot) < records.size() && records[slot].built ? &records[slot].view : nullptr;
}
void TextRecords::retire(int slot) {
  if (slot >= 0 && static_cast<size_t>(slot) < records.size()) records[slot] = Record{};
}
}
