#include "slot_records.h"
#include "backdrop_style.h"
#include "effect_style.h"
#include "style_entries.h"
#include "style_policy.h"
#include "style_store.h"
#include "../scene_slots.h"
#include "../../paint/paint_facts.h"
#include "../../scene_table.h"

#include <cmath>
#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

extern "C" int peach_style_family_cache(int slot, unsigned family, int operation);

namespace peach_style_store {
namespace {

constexpr uint32_t kFilter = field("backdropFilter");
constexpr uint32_t kMaterial = field("_uiBlurMaterial");
constexpr uint32_t kMatrix = field("_backdropColorMatrix");
constexpr uint32_t kLegacy = field("_legacyVibrancy");
constexpr uint32_t kPlus = field("_plusVibrancy");
constexpr uint32_t kWarp = field("_coreAnimationWarp");
constexpr uint32_t kBackdropFields[] = {kFilter, kMaterial, kMatrix, kLegacy, kPlus, kWarp};

struct SubtreeRead {
  uint64_t revision = 0;
  bool reads = false;
};
SlotRecords<BackdropRecord> records;
std::vector<SubtreeRead> subtrees;
BackdropRecord scratch;
uint64_t revision = 1;
bool paintedBackdrops = false;

bool reads(const BackdropRecord& r) {
  return r.sigma > 0 || r.variableMaterial || r.matrix || r.legacy || r.plus ||
         r.warpReadsBackdrop();
}

}  // namespace

bool backdropStyleOwns(uint32_t f) {
  return std::ranges::find(kBackdropFields, f) != std::end(kBackdropFields);
}

uint32_t stageBackdropStyle(int slot, const peach_paint::PaintStyleFacts& style, bool initial) {
  using namespace peach_paint;
  constexpr unsigned family = 16, needsClear = 1, authoredPresence = 1u << 8;
  const bool present = std::ranges::any_of(kBackdropFields, [&](uint32_t key) {
    const auto* item = style.key(key);
    return item && (item->value.defined() || (item->flags & kKeyLive));
  });
  if (!present && (initial || !peach_style_family_cache(slot, family, needsClear))) return PEACH_OK;
  std::vector<peach_style_entry> entries;
  entries.reserve(16);
  const auto value = [&](uint32_t key) -> const PaintValue& {
    static const PaintValue empty;
    const auto* item = style.key(key);
    return item ? item->value : empty;
  };
  const auto number = [&](uint32_t key, double raw) {
    entries.push_back({key, PEACH_STYLE_NUMBER, {raw}});
  };
  const auto numbers = [&](uint32_t key, std::span<const double> values) {
    entries.push_back({key, PEACH_STYLE_NUMBERS, {double(values.size())}});
    const size_t start = entries.size();
    entries.resize(start + (values.size_bytes() + sizeof(peach_style_entry) - 1) /
                              sizeof(peach_style_entry));
    if (!values.empty()) std::memcpy(entries.data() + start, values.data(), values.size_bytes());
  };
  const auto unset = [&](uint32_t key) { entries.push_back({key, PEACH_STYLE_UNSET, {}}); };
  if (present) {
    const auto& filter = value(kFilter);
    const double sigma = filter.kind == kString
        ? peach_style_policy::numberText(peach_style_policy::trim(filter.text))
        : filter.numericValue();
    const double kind = std::isnan(sigma) ? 2 : std::isinf(sigma) ? (sigma < 0 ? -1 : 1) : 0;
    const auto* authored = style.key(kFilter);
    entries.push_back({kFilter, PEACH_STYLE_NUMBER,
        {kind == 0 ? sigma : 0, kind, double(authored && (authored->flags & kKeyTruthy))}});
    number(kMaterial, value(kMaterial).get("variableBlur").truthy());
    const auto& warp = value(kWarp);
    number(kWarp, warp.truthy() ? (warp.get("backdrop").truthy() ? 2 : 1) : 0);
    const auto& matrix = value(kMatrix);
    if (matrix.truthy()) {
      std::vector<double> values;
      values.reserve(matrix.elements.size());
      for (const auto& coefficient : matrix.elements) values.push_back(coefficient.numericValue());
      numbers(kMatrix, values);
    } else unset(kMatrix);
    const auto& vibrancy = value(kLegacy);
    if (vibrancy.truthy()) number(kLegacy, vibrancy.text == "dark" ? 2 : 1);
    else unset(kLegacy);
    const auto& plus = value(kPlus);
    if (plus.truthy()) {
      const auto color = [&](const PaintValue& value, const char* scheme, double* out) {
        const auto& source = value.kind == kObject ? value.get(scheme) : value;
        const auto parsed = !value.defined() || value.isNull() ? peach_style_policy::rgba(0xff000000) :
            source.isNumber() ? peach_style_policy::rgba(source.number) :
            source.isString() ? peach_style_policy::cssColor(source.text) : peach_style_policy::Value{};
        if (parsed.kind == PEACH_SERVICE_ARRAY)
          for (unsigned channel = 0; channel < 4; ++channel) out[channel] = parsed.items[channel].number;
      };
      const auto& darker = plus.get("darker");
      const auto& lighter = plus.get("lighter");
      std::array<double, 17> channels{double(darker.defined() + 2 * lighter.defined())};
      color(darker, "light", channels.data() + 1);
      color(darker, "dark", channels.data() + 5);
      color(lighter, "light", channels.data() + 9);
      color(lighter, "dark", channels.data() + 13);
      numbers(kPlus, channels);
    } else unset(kPlus);
  } else {
    for (const auto key : kBackdropFields) unset(key);
  }
  return peach_core_scene::stageStyleFamily(slot, entries.data(),
      entries.size() * sizeof(peach_style_entry), family | (present ? authoredPresence : 0));
}

bool backdropStyleValid(const peach_style_entry& entry) {
  if (entry.unit == PEACH_STYLE_UNSET) return true;
  if (entry.field == kMatrix) {
    const double count = entry.value[0];
    if (entry.unit != PEACH_STYLE_NUMBERS || (count != 15 && count != 19 && count != 20))
      return false;
    const double* values = styleNumbers(entry);
    const int used = count == 19 ? 19 : 15;
    for (int i = 0; i < used; i++) if (!std::isfinite(values[i])) return false;
    return true;
  }
  if (entry.field == kPlus) {
    if (entry.unit != PEACH_STYLE_NUMBERS || entry.value[0] != 17) return false;
    const double* values = styleNumbers(entry);
    if (values[0] < 0 || values[0] > kAdaptivePlusVibrancy || std::floor(values[0]) != values[0])
      return false;
    for (int i = 1; i < 17; ++i) if (!std::isfinite(values[i])) return false;
    return true;
  }
  if (entry.unit != PEACH_STYLE_NUMBER) return false;
  if (entry.field == kWarp)
    return entry.value[0] == 0 || entry.value[0] == 1 || entry.value[0] == 2;
  if (entry.field == kLegacy)
    return entry.value[0] == 1 || entry.value[0] == 2;
  if (entry.field != kFilter)
    return entry.value[0] == 0 || entry.value[0] == 1;
  const double kind = entry.value[1];
  if (kind == 0) return std::isfinite(entry.value[0]);
  return kind == 1 || kind == -1 || kind == 2;
}

void backdropStyleSet(int slot, const peach_style_entry& entry) {
  if (slot >= 0) ensureBackdropCapacity(static_cast<size_t>(slot) + 1);
  if (slot >= 0) markStyleRecordSlot(slot, kStyleFamilyBackdrop);
  auto& r = slot < 0 ? scratch : records.write(slot);
  const bool unset = entry.unit == PEACH_STYLE_UNSET;
  const bool present = !unset && entry.value[0] != 0;
  switch (entry.field) {
    case kFilter:
      r.filter = !unset && entry.value[2] != 0;
      r.quarterResolution = !unset && entry.value[3] == kQuarterBackdropResolution;
      r.sigma = unset ? 0 : entry.value[1] == 2
                                    ? std::numeric_limits<double>::quiet_NaN()
                                    : entry.value[1] == 0 ? entry.value[0]
                                    : entry.value[1] * std::numeric_limits<double>::infinity();
      break;
    case kMaterial: r.variableMaterial = present; break;
    case kWarp: r.warp = unset ? 0 : entry.value[0]; break;
    case kMatrix:
      r.matrix = !unset;
      if (!unset) {
        const double* values = styleNumbers(entry);
        std::copy_n(values, 15, r.colorMatrix.begin());
        if (entry.value[0] == 19) std::copy_n(values + 15, 4, r.matrixCoverage.begin());
        else r.matrixCoverage = {0, 0, 0, 1};
      }
      break;
    case kLegacy:
      r.legacy = unset ? 0 : static_cast<int>(entry.value[0]);
      break;
    case kPlus:
      r.plus = !unset;
      r.plusColors = unset || !std::isfinite(styleNumbers(entry)[0])
          ? 0 : static_cast<int>(styleNumbers(entry)[0]);
      if (!unset) std::copy_n(styleNumbers(entry) + 1, 16, r.vibrancyColors.begin());
      break;
  }
  if (slot >= 0) ++revision;
}

bool hasSubtreeMemo = false;

void ensureBackdropCapacity(size_t capacity) {
  if (records.size() >= capacity) return;
  records.resize(capacity);
  subtrees.resize(capacity);
}

void retireBackdropSlot(int slot) {
  if (slot < 0 || static_cast<size_t>(slot) >= records.size()) return;
  if (records.empty() && !hasSubtreeMemo) return;
  const bool hadRecord = records.find(slot) != nullptr;
  if (hadRecord) records.reset(slot);
  const bool hadSubtree = hasSubtreeMemo && (subtrees[slot].revision != 0 || subtrees[slot].reads);
  if (hadSubtree) subtrees[slot] = {};
  if (hadRecord || hadSubtree) ++revision;
}

void backdropTopologyChanged() { ++revision; }

void backdropPaintChanged(int slot) {
  ensureBackdropCapacity(static_cast<size_t>(slot) + 1);
  paintedBackdrops = true;
  ++revision;
}

double backdropSigma(int slot) {
  const auto* filter = peach_paint::styleFacts(slot).key(kFilter);
  if (filter && filter->value.kind == peach_paint::kNumber) return filter->value.number;
  return backdropRecord(slot).sigma;
}

const BackdropRecord& backdropRecord(int slot) {
  static const BackdropRecord empty;
  if (slot < 0) return scratch;
  return static_cast<size_t>(slot) < records.size() ? records.read(slot) : empty;
}

bool backdropFilterPresent(int slot) {
  return slot < 0 ? scratch.filter
                  : static_cast<size_t>(slot) < records.size() && records.read(slot).filter;
}

bool backdropSubtreeReads(int slot) {
  using namespace peach_scene;
  if ((records.empty() && !paintedBackdrops) || slot < 0) return false;
  hasSubtreeMemo = true;
  // descendants without a backdrop style are past the styled slots
  const auto memo = [](int node) -> SubtreeRead& {
    ensureBackdropCapacity(static_cast<size_t>(node) + 1);
    return subtrees[node];
  };
  if (memo(slot).revision == revision) return subtrees[slot].reads;
  std::vector<std::pair<int, bool>> pending{{slot, false}};
  const size_t maxSteps = std::max<size_t>(records.size() * 4, 4096);
  for (size_t steps = 0; !pending.empty() && steps < maxSteps; ++steps) {
    const auto [current, expanded] = pending.back();
    if (current < 0 || memo(current).revision == revision) {
      pending.pop_back();
      continue;
    }
    const int first = scene_integers[current * kI32Stride + kFirstChild];
    if (reads(records.read(current)) ||
        ((peach_paint::styleFacts(current).policyBits & peach_paint::kPolicyBackdropFilter) &&
         backdropSigma(current) > 0)) {
      markStyleRecordSlot(current, kStyleFamilyBackdrop);
      memo(current) = {revision, true};
      pending.pop_back();
      continue;
    }
    if (!expanded) {
      pending.back().second = true;
      for (int child = first, sibs = 0; child >= 0 && sibs < static_cast<int>(maxSteps);
           child = scene_integers[child * kI32Stride + kNextSibling], ++sibs)
        if (memo(child).revision != revision) pending.emplace_back(child, false);
      continue;
    }
    bool contains = false;
    for (int child = first, sibs = 0; child >= 0 && sibs < static_cast<int>(maxSteps);
         child = scene_integers[child * kI32Stride + kNextSibling], ++sibs)
      contains |= memo(child).reads;
    markStyleRecordSlot(current, kStyleFamilyBackdrop);
    memo(current) = {revision, contains};
    pending.pop_back();
  }
  return subtrees[slot].reads;
}

}  // namespace peach_style_store

namespace peach_style_store {
bool backdropStyleReads(int backdropSlot, int effectSlot, int flags) {
  const auto& backdrop = backdropRecord(backdropSlot);
  const auto& effect = effectRecord(effectSlot);
  return backdropSigma(backdropSlot) > 0 ||
         effect.glass || effect.tenantBlur || (flags & 3) ||
         backdrop.matrix || backdrop.legacy || backdrop.plus || backdrop.warpReadsBackdrop();
}
}
#include <emscripten/emscripten.h>
extern "C" EMSCRIPTEN_KEEPALIVE int peach_style_reads_backdrop(int backdropSlot, int effectSlot, int flags) {
  return peach_style_store::backdropStyleReads(backdropSlot,effectSlot,flags);
}
