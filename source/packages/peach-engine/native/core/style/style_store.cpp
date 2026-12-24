#include "style_store.h"
#include "style_entries.h"
#include "layout_style.h"
#include "slot_records.h"
#include "transform_style.h"
#include "../scene_snapshot.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string_view>
#include <utility>

namespace peach_style_store {

namespace {
// a publisher can still hold an id after its last slot releases it.
constexpr uint32_t kIndexBits = 20;
constexpr uint32_t kGenerationStep = 1u << kIndexBits;
constexpr uint32_t kIndexMask = kGenerationStep - 1;
constexpr size_t kPrivate = SIZE_MAX;
struct AuthoredStyle {
  std::vector<peach_style_entry> entries;
  DerivedStyleRecords derived;
  size_t hash = 0;
  size_t bucket = kPrivate;
  uint32_t id = 0;
  uint32_t references = 0;
  uint32_t lastEdit = 0;
  bool hasSlotEffects = false;
};
struct EntrySpan {
  const peach_style_entry* entry = nullptr;
  size_t length = 0;
};
inline bool sameStyleBytes(const void* lhs, const void* rhs, size_t bytes) {
  const auto* a = static_cast<const uint8_t*>(lhs);
  const auto* b = static_cast<const uint8_t*>(rhs);
  for (size_t i = 0; i < bytes; i += 8) {
    uint64_t wa, wb;
    std::memcpy(&wa, a + i, 8);
    std::memcpy(&wb, b + i, 8);
    if (wa != wb) return false;
  }
  return true;
}

struct StyleValue {
  const peach_style_entry* data;
  size_t size;
  size_t hash;
  const peach_style_entry* replacement = nullptr;
  size_t position = 0;

  bool matches(const std::vector<peach_style_entry>& entries) const {
    if (size != entries.size()) return false;
    if (!replacement) return sameStyleBytes(entries.data(), data, size * sizeof(*data));
    return sameStyleBytes(entries.data(), data, position * sizeof(*data)) &&
        sameStyleBytes(&entries[position], replacement, sizeof(*data)) &&
        sameStyleBytes(entries.data() + position + 1, data + position + 1,
                       (size - position - 1) * sizeof(*data));
  }

  void assign(std::vector<peach_style_entry>& entries) const {
    if (entries.data() != data) entries.assign(data, data + size);
    if (replacement) entries[position] = *replacement;
  }
};
struct ScalarEdit {
  uint32_t from = 0;
  uint32_t to = 0;
  peach_style_entry entry;
};
struct InitialStyle {
  std::vector<peach_style_entry> entries;
  size_t hash = 0;
  uint32_t id = 0;
};
SlotRecords<uint32_t> stylesBySlot;
SlotRecords<AuthoredStyle> styles;
std::array<ScalarEdit, 256> scalarEdits{};
std::array<InitialStyle, 1024> initialStyles{};
std::vector<uint32_t> available;
std::vector<AuthoredStyle*> entryIndex(16);
size_t indexedStyles = 0;
uint32_t styleEpoch = 0;
std::vector<std::pair<int, uint32_t>> privateStyles;
std::vector<EntrySpan> patch;
std::vector<peach_style_entry> merged;

std::string_view styleBytes(const peach_style_entry* entries, size_t count) {
  return {reinterpret_cast<const char*>(entries), count * sizeof(*entries)};
}

size_t entryHash(const peach_style_entry& entry, size_t position) {
  uint64_t words[5];
  static_assert(sizeof words == sizeof entry);
  std::memcpy(words, &entry, sizeof words);
  uint64_t hash = (words[0] + 0x9e3779b97f4a7c15ull) * (words[1] ^ 0xa0761d6478bd642full);
  hash ^= (words[2] + 0xe7037ed1a0b428dbull) * (words[3] ^ 0x8ebc6af09c88c6e3ull);
  hash ^= (words[4] + 0x589965cc75374cc3ull) * ((position + 1) * 0x1d8e4e27c47d124full);
  hash ^= hash >> 32;
  hash *= 0xd6e8feb86659fd93ull;
  return static_cast<size_t>(hash ^ (hash >> 32));
}

size_t styleHash(const peach_style_entry* entries, size_t count) {
  size_t hash = count;
  for (size_t i = 0; i < count; ++i) hash ^= entryHash(entries[i], i);
  return hash;
}

bool hasNextGeneration(uint32_t id) { return id <= UINT32_MAX - kGenerationStep; }

size_t findBucket(const StyleValue& value) {
  const auto mask = entryIndex.size() - 1;
  size_t bucket = value.hash & mask;
  while (const auto* candidate = entryIndex[bucket]) {
    if (candidate->hash == value.hash && value.matches(candidate->entries)) break;
    bucket = (bucket + 1) & mask;
  }
  return bucket;
}

void indexStyle(AuthoredStyle& style) {
  const auto mask = entryIndex.size() - 1;
  size_t bucket = style.hash & mask;
  while (entryIndex[bucket]) bucket = (bucket + 1) & mask;
  entryIndex[bucket] = &style;
  style.bucket = bucket;
}

size_t unindex(const AuthoredStyle& style) {
  const auto mask = entryIndex.size() - 1;
  size_t hole = style.bucket;
  for (size_t bucket = (hole + 1) & mask; auto* candidate = entryIndex[bucket]; bucket = (bucket + 1) & mask) {
    // move candidates that would otherwise stop probing at the new hole.
    if (((bucket - candidate->hash) & mask) >= ((bucket - hole) & mask)) {
      entryIndex[hole] = candidate;
      candidate->bucket = hole;
      hole = bucket;
    }
  }
  entryIndex[hole] = nullptr;
  return hole;
}

void insertStyle(AuthoredStyle& style, size_t bucket) {
  if (++indexedStyles > (entryIndex.size() * 5) / 8) {
    std::vector<AuthoredStyle*> previous;
    previous.swap(entryIndex);
    entryIndex.resize(previous.size() * 2);
    for (auto* indexed : previous) if (indexed) indexStyle(*indexed);
    indexStyle(style);
  } else {
    entryIndex[bucket] = &style;
    style.bucket = bucket;
  }
}

void release(AuthoredStyle& style) {
  if (--style.references != 0) return;
  if (style.bucket != kPrivate) {
    unindex(style);
    --indexedStyles;
    style.bucket = kPrivate;
  }
  style.derived = {};
  style.hasSlotEffects = false;
  std::vector<peach_style_entry>().swap(style.entries);
  if (hasNextGeneration(style.id)) available.push_back(style.id & kIndexMask);
}

void useStyle(int slot, AuthoredStyle* previous, AuthoredStyle& next) {
  if (static_cast<size_t>(slot) >= stylesBySlot.size()) stylesBySlot.resize(size_t(slot) + 1);
  stylesBySlot.write(slot) = next.id;
  ++next.references;
  if (previous) release(*previous);
}

DerivedStyleRecords* intern(int slot, AuthoredStyle* record, const StyleValue& value,
                            bool* skipSlotEffects = nullptr) {
  // read before release, which clears it when this slot held the last reference
  const bool hadSlotEffects = record && record->hasSlotEffects;
  if (value.size == 0) {
    if (record) {
      stylesBySlot.reset(slot);
      release(*record);
    }
    if (skipSlotEffects) *skipSlotEffects = !hadSlotEffects;
    return nullptr;
  }

  const auto bucket = findBucket(value);
  auto* next = entryIndex[bucket];
  const bool changed = !next;
  if (next) {
    if (next == record) {
      if (skipSlotEffects) *skipSlotEffects = !next->hasSlotEffects;
      return nullptr;
    }
  } else if (record && record->references == 1 && hasNextGeneration(record->id)) {
    value.assign(record->entries);
    record->id += kGenerationStep;
    if (record->bucket == kPrivate) {
      record->hash = value.hash;
      insertStyle(*record, bucket);
    } else {
      const auto hole = unindex(*record);
      record->hash = value.hash;
      const auto mask = entryIndex.size() - 1;
      record->bucket = ((hole - value.hash) & mask) < ((bucket - value.hash) & mask) ? hole : bucket;
      entryIndex[record->bucket] = record;
    }
    stylesBySlot.write(slot) = record->id;
    return &record->derived;
  } else {
    uint32_t recordIndex;
    if (available.empty()) {
      recordIndex = styles.size();
      if (recordIndex > kIndexMask) std::abort();
      styles.resize(size_t(recordIndex) + 1);
    } else {
      recordIndex = available.back();
      available.pop_back();
    }
    next = &styles.write(recordIndex);
    next->id = next->id ? next->id + kGenerationStep : recordIndex + kGenerationStep;
    next->hasSlotEffects = false;
    value.assign(next->entries);
    if (record) {
      next->derived = record->derived;
      next->hasSlotEffects = record->hasSlotEffects;
    }
    next->hash = value.hash;
    insertStyle(*next, bucket);
  }
  useStyle(slot, record, *next);
  if (!changed && skipSlotEffects)
    *skipSlotEffects = !next->hasSlotEffects && !hadSlotEffects;
  return changed ? &next->derived : nullptr;
}
}  // namespace

void settleStyleEntries() {
  ++styleEpoch;
  size_t kept = 0;
  for (const auto& pending : privateStyles) {
    const auto [slot, index] = pending;
    const auto id = authoredStyleId(slot);
    if (!id || (id & kIndexMask) != index) continue;
    auto* stylePtr = styles.find(index);
    if (!stylePtr) continue;
    auto& style = *stylePtr;
    if (style.bucket != kPrivate) continue;
    if (styleEpoch - style.lastEdit <= 1) {
      privateStyles[kept++] = pending;
      continue;
    }
    const auto& entries = style.entries;
    style.hash = styleHash(entries.data(), entries.size());
    const auto bucket = findBucket({entries.data(), entries.size(), style.hash});
    if (auto* next = entryIndex[bucket]) useStyle(slot, &style, *next);
    else insertStyle(style, bucket);
  }
  privateStyles.resize(kept);
}

void markAuthoredSlotEffects(int slot) {
  const auto id = authoredStyleId(slot);
  if (id) {
    if (auto* style = styles.find(id & kIndexMask)) style->hasSlotEffects = true;
  }
}

DerivedStyleRecords* retainStyleEntries(int slot, const peach_style_entry* entries, size_t count,
                                        bool* skipSlotEffects) {
  if (skipSlotEffects) *skipSlotEffects = false;
  if (!count) {
    if (skipSlotEffects) *skipSlotEffects = true;
    return nullptr;
  }
  const auto previousId = authoredStyleId(slot);
  auto* record = previousId ? styles.find(previousId & kIndexMask) : nullptr;
  const auto& previous = record ? record->entries : authoredStyleEntriesById(0);
  InitialStyle* initial = nullptr;
  size_t initialHash = 0;
  if (!record && count >= 1 && count <= 64) {
    initialHash = entryHash(entries[0], 0) ^ entryHash(entries[count / 2], count / 2) ^
        entryHash(entries[count - 1], count);
    initial = &initialStyles[initialHash & (initialStyles.size() - 1)];
    if (initial->id && initial->hash == initialHash && initial->entries.size() == count &&
        sameStyleBytes(initial->entries.data(), entries, count * sizeof(*entries))) {
      auto* cached = styles.find(initial->id & kIndexMask);
      if (cached && cached->id == initial->id && cached->references) {
        useStyle(slot, nullptr, *cached);
        if (skipSlotEffects) *skipSlotEffects = !cached->hasSlotEffects;
        return nullptr;
      }
    }
  }
  std::vector<peach_style_entry> replacement;
  constexpr uint32_t kLayoutWrite = field("__layoutWrite");
  size_t overwrite = count;
  for (size_t i = 0; i < count; i += styleSpan<false>(entries + i, count - i)) {
    if (entries[i].field == kLayoutWrite) { overwrite = i; break; }
  }
  if (overwrite < count) {
    initial = nullptr;
    for (size_t i = 0; i < previous.size(); i += styleSpan<false>(previous.data() + i, previous.size() - i)) {
      const uint32_t field = previous[i].field;
      if (layoutStyleOwns(field)) replacement.push_back({field, PEACH_STYLE_UNSET, {}});
    }
    replacement.insert(replacement.end(), entries, entries + overwrite);
    replacement.insert(replacement.end(), entries + overwrite + 1, entries + count);
    entries = replacement.data();
    count = replacement.size();
    if (!count) return nullptr;
  }
  if (count == previous.size() &&
      sameStyleBytes(entries, previous.data(), count * sizeof(*entries))) {
    if (skipSlotEffects && record) *skipSlotEffects = !record->hasSlotEffects;
    return nullptr;
  }

  if (count == 1 && entries->unit != PEACH_STYLE_DARK && entries->unit != PEACH_STYLE_UNSET) {
    ScalarEdit* edit = nullptr;
    if (record && record->references > 1) {
      edit = &scalarEdits[previousId % scalarEdits.size()];
      if (edit->from == previousId && styleBytes(&edit->entry, 1) == styleBytes(entries, 1)) {
        auto* next = styles.find(edit->to & kIndexMask);
        if (next && next->id == edit->to && next->references) {
          useStyle(slot, record, *next);
          if (skipSlotEffects) *skipSlotEffects = !next->hasSlotEffects;
          return nullptr;
        }
      }
    }
    if (previous.empty()) {
      auto* updated = intern(slot, record, {entries, count, styleHash(entries, count)}, skipSlotEffects);
      if (initial) {
        initial->entries.assign(entries, entries + count);
        initial->hash = initialHash;
        initial->id = authoredStyleId(slot);
      }
      return updated;
    }

    size_t index = 0;
    while (index < previous.size() && previous[index].field < entries->field)
      index += styleSpan<false>(previous.data() + index, previous.size() - index);
    if (index < previous.size() && previous[index].field == entries->field &&
        styleSpan<false>(previous.data() + index, previous.size() - index) == 1 &&
        (index + 1 == previous.size() || previous[index + 1].field != entries->field)) {
      if (styleBytes(entries, 1) == styleBytes(previous.data() + index, 1)) {
        if (skipSlotEffects && record) *skipSlotEffects = !record->hasSlotEffects;
        return nullptr;
      }
      if (record->references == 1 && hasNextGeneration(previousId)) {
        if (record->bucket != kPrivate) {
          unindex(*record);
          --indexedStyles;
          record->bucket = kPrivate;
          privateStyles.emplace_back(slot, previousId & kIndexMask);
        }
        record->entries[index] = *entries;
        record->lastEdit = styleEpoch;
        record->id = previousId + kGenerationStep;
        stylesBySlot.write(slot) = record->id;
        return &record->derived;
      }
      // the other words keep their positions, so their hash contributions stay the same.
      const auto before = record->bucket == kPrivate ? styleHash(previous.data(), previous.size()) : record->hash;
      const auto hash = before ^ entryHash(previous[index], index) ^ entryHash(*entries, index);
      auto* updated = intern(slot, record, {previous.data(), previous.size(), hash, entries, index}, skipSlotEffects);
      if (edit) *edit = {previousId, authoredStyleId(slot), *entries};
      return updated;
    }
  }

  patch.clear();
  for (size_t index = 0; index < count;) {
    const auto* entry = entries + index;
    const auto length = styleSpan<false>(entry, count - index);
    patch.push_back({entry, length});
    index += length;
  }
  std::sort(patch.begin(), patch.end(), [](const auto& a, const auto& b) {
    return a.entry->field == b.entry->field ? a.entry < b.entry : a.entry->field < b.entry->field;
  });

  merged.clear();
  const auto append = [](EntrySpan span) {
    if (span.length) merged.insert(merged.end(), span.entry, span.entry + span.length);
  };
  size_t old = 0;
  for (size_t update = 0; update < patch.size();) {
    const uint32_t field = patch[update].entry->field;
    const size_t start = old;
    while (old < previous.size() && previous[old].field < field)
      old += styleSpan<false>(previous.data() + old, previous.size() - old);
    if (start != old) append({previous.data() + start, old - start});
    EntrySpan light, dark;
    while (old < previous.size() && previous[old].field == field) {
      const auto* entry = previous.data() + old;
      const auto length = styleSpan<false>(entry, previous.size() - old);
      (entry->unit == PEACH_STYLE_DARK ? dark : light) = {entry, length};
      old += length;
    }
    do {
      const auto span = patch[update++];
      if (span.entry->unit == PEACH_STYLE_DARK) dark = span;
      else {
        dark = {};
        light = span.entry->unit == PEACH_STYLE_UNSET ? EntrySpan{} : span;
      }
    } while (update < patch.size() && patch[update].entry->field == field);
    append(light);
    append(dark);
  }
  if (old < previous.size()) append({previous.data() + old, previous.size() - old});

  auto* updated = intern(slot, record, {merged.data(), merged.size(), styleHash(merged.data(), merged.size())}, skipSlotEffects);
  if (initial) {
    initial->entries.assign(entries, entries + count);
    initial->hash = initialHash;
    initial->id = authoredStyleId(slot);
  }
  return updated;
}

StylePatch::~StylePatch() {
  for (const auto& [before, after] : results_) {
    if (after) {
      if (auto* style = styles.find(after & kIndexMask)) release(*style);
    }
  }
}

bool StylePatch::bind(int slot, uint32_t before) const {
  const auto result = results_.find(before);
  if (result == results_.end()) return false;
  const auto after = result->second;
  if (before == after) return true;
  auto* previous = before ? styles.find(before & kIndexMask) : nullptr;
  if (after) {
    auto* target = styles.find(after & kIndexMask);
    if (!target) return false;
    useStyle(slot, previous, *target);
  } else {
    stylesBySlot.reset(slot);
    if (previous) release(*previous);
  }
  return true;
}

void StylePatch::remember(int slot, uint32_t before) {
  const auto after = authoredStyleId(slot);
  results_.emplace(before, after);
  // a later batch may replace the slot's intermediate style.
  if (after) {
    if (auto* style = styles.find(after & kIndexMask)) ++style->references;
  }
}

uint32_t authoredStyleId(int slot) {
  return slot < 0 ? 0 : stylesBySlot.read(slot);
}

const DerivedStyleRecords* authoredDerivedStyles(int slot) {
  const auto id = authoredStyleId(slot);
  const auto* style = id ? styles.find(id & kIndexMask) : nullptr;
  return style ? &style->derived : nullptr;
}

const std::vector<peach_style_entry>& authoredStyleEntriesById(uint32_t id) {
  static const std::vector<peach_style_entry> empty;
  const auto* style = id ? styles.find(id & kIndexMask) : nullptr;
  return style && style->id == id ? style->entries : empty;
}

uint64_t authoredStyleRevision(int slot) { return authoredStyleId(slot); }

std::vector<peach_style_entry> authoredStyleEntries(int slot) {
  return authoredStyleEntriesById(authoredStyleId(slot));
}

void snapshotAuthored(peach_core_scene::SnapshotWriter& out) {
  std::map<uint32_t, std::vector<int>> slotsByStyle;
  for (int slot = 0; size_t(slot) < stylesBySlot.size(); ++slot) {
    const auto id = authoredStyleId(slot);
    if (id) slotsByStyle[id].push_back(slot);
  }
  out.value(static_cast<uint32_t>(slotsByStyle.size()));
  for (const auto& [id, slots] : slotsByStyle) {
    out.vector(authoredStyleEntriesById(id));
    out.vector(slots);
  }
}

void restoreAuthored(peach_core_scene::SnapshotReader& in, void (*retirePaint)(int)) {
  for (int slot = 0; size_t(slot) < stylesBySlot.size(); ++slot) {
    if (authoredStyleId(slot)) {
      retirePaint(slot);
      resetAuthored(slot);
    }
  }
  privateStyles.clear();
  const auto count = in.value<uint32_t>();
  std::vector<peach_style_entry> entries;
  std::vector<int> slots;
  for (uint32_t index = 0; index < count; ++index) {
    in.vector(entries);
    in.vector(slots);
    for (const int slot : slots)
      applyStyleEntries(slot, entries.data(), entries.size());
  }
}

bool useCachedStyleId(int slot, uint32_t id, bool* hasSlotEffects) {
  if (slot < 0 || !id || authoredStyleId(slot) != 0) return false;
  const uint32_t index = id & kIndexMask;
  if (index >= styles.size()) return false;
  auto* cached = styles.find(index);
  if (!cached || cached->id != id || !cached->references) return false;
  if (!hasSlotEffects && cached->hasSlotEffects) return false;
  if (hasSlotEffects) *hasSlotEffects = cached->hasSlotEffects;
  useStyle(slot, nullptr, *cached);
  return true;
}

void retireStyleRecordsBulk(const int32_t* slots, size_t count);

void resetAuthored(int slot) {
  if (slot < 0) return;
  if (const auto* id = stylesBySlot.find(static_cast<size_t>(slot)); id && *id) {
    const uint32_t index = *id & kIndexMask;
    stylesBySlot.reset(static_cast<size_t>(slot));
    if (auto* style = styles.find(index)) release(*style);
  }
  retireStyleRecords(slot);
}

void resetAuthoredBulk(const int32_t* slots, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    const int slot = slots[i];
    if (slot < 0) continue;
    if (const auto* id = stylesBySlot.find(static_cast<size_t>(slot)); id && *id) {
      const uint32_t index = *id & kIndexMask;
      stylesBySlot.reset(static_cast<size_t>(slot));
      if (auto* style = styles.find(index)) release(*style);
    }
  }
  retireStyleRecordsBulk(slots, count);
}

}  // namespace peach_style_store
