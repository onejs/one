#pragma once
#include "../core/peach_core_text.h"
#include <cmath>
#include <deque>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach_text {
std::vector<peach_font_axis> fontVariationAxes(std::string_view);
std::pair<double, bool> pillSpacing(const peach_text_run* runs, size_t index);

struct Font {
  peach_font_descriptor descriptor{};
  std::vector<peach_font_axis> axes;
  std::vector<peach_font_feature> features;
};
using FontKey = std::tuple<uint32_t, uint32_t, uint32_t, double, uint32_t, uint32_t>;

struct Record {
  peach_text_record view{};
  std::string text;
  std::vector<peach_text_run> runs;
  // what the record was built from, so a rebuild that changes nothing keeps its revisions
  bool built = false;
};

struct Attributes {
  float color[4] = {0, 0, 0, 1};
  double opacity = 1;
  float background[4] = {0, 0, 0, 0};
  double backgroundRadius = 0;
  double backgroundPaddingX = 0;
  double fontSize = 14;
  uint32_t weight = 400;
  uint32_t italic = 0;
  uint32_t family = 0;
  uint32_t variation = 0;
  uint32_t variant = 0;
  double lineHeight = NAN;
  double letterSpacing = NAN;
  uint32_t decoration = 0;
  uint32_t decorationStyle = 0;
  float decorationColor[4] = {0, 0, 0, 0};
  float shadowColor[4] = {0, 0, 0, 0};
  double shadowOffset[2] = {0, 0};
  double shadowRadius = 0;
  uint32_t transform = 0;
  uint32_t allowFontScaling = 1;
  double maxFontSizeMultiplier = NAN;
  uint8_t dynamicTypeRamp = 0;
  bool fontSizeSpecified = false;
  uint8_t fontSmoothing = 0;
};

class TextSlots {
 public:
  virtual ~TextSlots() = default;
  virtual peach_node handle(int slot) const = 0;
  virtual int firstChild(int slot) const = 0;
  virtual int nextSibling(int slot) const = 0;
  virtual bool isText(int slot) const = 0;
  virtual std::string_view text(int slot) const = 0;
  virtual Attributes attributes(int slot, Attributes inherited, bool span) const = 0;
  virtual void attachmentSize(int slot, double* size) const = 0;
};
enum class TextChange { same, paint, metrics };
class TextRecords {
 public:
  TextRecords() = default;
  TextRecords(const TextRecords&) = delete;
  TextRecords& operator=(const TextRecords&) = delete;
  uint32_t atom(std::string_view text);
  peach_font intern(const Attributes& attributes);
  TextChange update(const TextSlots& slots, int slot, const peach_paragraph_props& props, bool dirty);
  const peach_text_record* read(int slot) const;
  void retire(int slot);
  std::deque<std::string> atoms{""};
  std::unordered_map<std::string_view, uint32_t> atomIds{{atoms.front(), 0}};
  std::deque<Font> fonts;
  std::map<FontKey, peach_font> fontIds;
  std::deque<Record> records;
  uint64_t revision = 0;
};
}
